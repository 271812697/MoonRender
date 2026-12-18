#include "editor/UI/TaskPanel/ShapeHelper.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "TopoShape.h"
#include "core/FeatureEntity.h"
#include "feature/FeatureSnapshot.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapePresentation.h"
#include "core/geometry/GeometryService.h"
#include <Core/Engine.h>
#include <Core/SceneSystem/SceneUtils.h>
#include "renderer/Context.h"
#include "Core/Global/ServiceLocator.h"
#include "core/ViewTool.h"
#include "core/log.h"
#include "renderer/SceneView.h"
#include "core/SelectionManager.h"
#include "Interactive/Interactive/ExecuteCommand.h"
#include "Interactive/Interactive/EventObject.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureOps.h"
#include <algorithm>
#include <Ecs/MaterialOps.h>
#include <Ecs/EntityInfoOps.h>
#include <tracy/Tracy.hpp>
namespace MOON {
	class ShapeHelper::Internal
	{
	public:
		Internal(ShapeHelper* s):self(s) {
		}
		~Internal() {
			SelectionManager::instance().RemoveObserver(selectObserver.tag);
			delete selectObserver.command;
		}
	protected:
		FeatureRef feature;
	private:
		friend ShapeHelper;
		ShapeHelper* self = nullptr;
		
		
		// 预览用的实体（形状由 EcsContext 按 entity 持有，见 docs/FeatureRebuild.md 阶段 C）
		::Ecs::Entity m_previewEntity;
		std::string name="GenerateShape";
		ExecuteCommandPair selectObserver;
		/** While a feature is edited its own shape is taken out of the scene and the
		 * shape below is shown instead; both flags remember what was on so that
		 * closing or cancelling the panel puts it back. */
		bool rolledBack = false;
		bool featureWasActive = false;
		bool baseWasActive = false;
	};
	ShapeHelper::ShapeHelper(FeatureRef feature):mInternal(new Internal(this))
	{
		mInternal->selectObserver = SelectionManager::instance().AddObserver(SelectAny, this, &ShapeHelper::onSelectAny);
		setFeature(feature);
	}
	ShapeHelper::~ShapeHelper()
	{
		// A panel can also be taken down without its cancel - the task view replaces
		// it, say - and the feature it rolled back has to go back on screen then too.
		// The feature is only touched while it is still part of the body: a panel that
		// was cancelled deletes the feature it created, and that pointer is dangling
		// by now.
		const FeatureRef feature = mInternal->feature;
		if (mInternal->rolledBack && feature
			&& FeatureBody::Containing(feature.GetGeometryHandle()) != nullptr) {
			restoreFeature();
		}
		delete mInternal;
	}
	void ShapeHelper::previewShape()
	{
		ZoneScoped;
		auto feature=getFeature();
		if (feature) {
			// The preview entity and its material are editor-side state; the shape itself
			// arrives through the geometry command recorded below (execute feature -> preview
			// shape delivered to the entity -> tessellation command updates its topology).
			auto& view = GetService(Editor::Panels::SceneView);
			auto scene = view.GetScene();
			Core::Engine& engine = GetService(Editor::Core::Context).engine;
			if (mInternal->m_previewEntity.isNull()) {
				// One preview entity at a time: an old one from a previous panel goes.
				::Ecs::Entity const stale = scene->FindEntityByName("TopoShapePreview");
				if (!stale.isNull()) {
					Core::SceneSystem::DestroyEntityTree(engine, *scene, stale);
				}
				mInternal->m_previewEntity =
					engine.CreateEntity("TopoShapePreview", "TopoShape");
				scene->AddEntity(mInternal->m_previewEntity);
			}
			auto* topoComp = MOON::TopoShapePresentation::Instance().Ensure(
				engine, *scene, mInternal->m_previewEntity, "TopoShapePreview");
			if (topoComp == nullptr) {
				CORE_ERROR("[ShapeHelper] the preview shape could not be made");
				return;
			}
			::Ecs::Entity const previewFaces =
				::Ecs::ChildEntityByName(*scene, mInternal->m_previewEntity, "AllFaces");
			::Rendering::Data::MaterialInstance* tempMat
				= previewFaces.isNull() ? nullptr : Ecs::MaterialAtIndex(*scene, previewFaces, 0);
			if (tempMat == nullptr) {
				CORE_ERROR("[ShapeHelper] the preview has no face material");
				return;
			}
			tempMat->SetProperty("u_Albedo", Maths::FVector4(mPreviewOption.r, mPreviewOption.g, mPreviewOption.b, mPreviewOption.a));
			if (mPreviewOption.isTransparent) {
				// Both styles are spelled out completely: a panel can switch
				// between them (a pattern that takes material away is drawn
				// differently from one that adds it), and a flag left over from
				// the other style would keep the preview hidden or on top.
				tempMat->SetTransparent(true);
				tempMat->SetBlendable(true);
				tempMat->SetDepthWriting(true);
				tempMat->SetDepthTest(true);
				tempMat->SetDrawOrder(0);
			}
			else {
				tempMat->SetTransparent(false);
				if (mPreviewOption.isBlend) {
					tempMat->SetBlendable(true);
					tempMat->SetDepthTest(false);
					tempMat->SetDepthWriting(false);
					tempMat->SetDrawOrder(10000);
				}
			}
			if (!mPreviewOption.useDomainColor) {
				tempMat->AddFeature("DISABLE_DOMAIN_COLOR");
			}
			tempMat->SetBackfaceCulling(false);
			tempMat->SetFrontfaceCulling(false);
			// One-way: the feature system recomputes the preview shape on its FIFO and the
			// preview entity is updated by its tessellation command; the editor waits for
			// neither result.
			FeatureEntity::PreviewFeature(feature, mInternal->m_previewEntity);
		}
	}
	void ShapeHelper::generateFinalShape()
	{
		ZoneScoped;
		auto feature = getFeature();
		if (feature) {
			// The refinement of the result is not done here any more: it belongs to
			// Feature::makeDone(), the point every committed result goes through, so
			// that a document that is read back produces the same shape this panel
			// does. makeDone() below is where it happens.
			//hide other features
			auto& view = GetService(Editor::Panels::SceneView);
			auto scene = view.GetScene();	
			for (const ::Ecs::Entity entity : scene->GetEntities()) {
				// A feature is an entity (feature/FeatureOps.h): asking the entity, not the actor,
				// is what keeps this working once a feature is drawn through an anchor actor.
				if (FeatureOps::FeatureOfEntity(entity)
					&& entity != FeatureEntity::EntityOf(feature)) {
					// Same flag on the descendants as Actor::SetActive used to write (stage C).
					::Ecs::SetActiveRecursive(*scene, entity, false);
					GetTreeViewSync.Update(entity);
				}
			}
			// The feature this panel belongs to is the tip again: it was taken out of
			// the scene while the panel was open (see rollBackToBase).
			if (!FeatureEntity::IsActive(feature)) {
				FeatureEntity::SetActive(feature, true);
				GetTreeViewSync.Update(FeatureEntity::EntityOf(feature));
			}
			mInternal->rolledBack = false;
			FeatureOps::MakeDoneAsync(feature);
			//clear preview
			const ::Ecs::Entity preview = scene->FindEntityByName("TopoShapePreview");
			if (!preview.isNull()) {
				GetTreeViewSync.Remove(preview);
				Core::SceneSystem::DestroyEntityTree(
					GetService(Editor::Core::Context).engine, *scene, preview);
			}
		}
	}
	void ShapeHelper::clearPreviewShape()
	{
		restoreFeature();
		// A cancelled panel leaves the feature with the shape its last preview
		// computed, and that one is the raw result. Refining it here keeps it like
		// every committed one instead of leaving a seam until the next recompute.
		const FeatureRef feature = getFeature();
		if (feature
			&& FeatureBody::Containing(feature.GetGeometryHandle()) != nullptr) {
			FeatureOps::RefineAsync(feature);
			// Discretizing again is what puts the merged faces on screen: the
			// topology tree that is drawn was built from the raw shape.
			FeatureOps::RefreshShapeDisplay(feature);
		}
		auto& view = GetService(Editor::Panels::SceneView);
		auto scene = view.GetScene();
		// The preview shape is a node of the scene, found by name and removed by entity
		// (stage C of docs/FeatureRebuild.md).
		auto preShape = scene != nullptr ? scene->FindEntityByName("TopoShapePreview") : ::Ecs::Entity{};
		if (!preShape.isNull()) {
			GetTreeViewSync.Remove(preShape);
			Core::SceneSystem::DestroyEntityTree(
				GetService(Editor::Core::Context).engine, *scene, preShape);
		}
	}
	void ShapeHelper::rollBackToBase()
	{
		const FeatureRef feature = getFeature();
		if (!feature || mInternal->rolledBack) {
			return;
		}
		// A feature that was never built has nothing in the scene, so there is nothing
		// to take out of it - and everything below it is still on screen, which is
		// exactly what the picks have to land on.
		bool hasShape = false;
		bool hasToolShape = false;
		if (!FeatureSnapshotStore::Get().TryGetShapePresence(
				feature.GetGeometryHandle(), hasShape, hasToolShape))
		{
			// The snapshot is only transiently unavailable (a command is in flight or the
			// service runs without the store); keep the old synchronous answer in that case.
			hasShape = !FeatureOps::FeatureShape(feature).isNull();
		}
		if (!hasShape) {
			return;
		}
		mInternal->featureWasActive = FeatureEntity::IsActive(feature);
		if (mInternal->featureWasActive) {
			FeatureEntity::SetActive(feature, false);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(feature));
		}
		const FeatureRef base = FeatureOps::BaseFeature(feature);
		mInternal->baseWasActive = base && FeatureEntity::IsActive(base);
		if (base && !mInternal->baseWasActive) {
			FeatureEntity::SetActive(base, true);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(base));
		}
		mInternal->rolledBack = true;
		CORE_INFO(
			"[ShapeHelper] {0}: the tip is rolled back to '{1}' while its panel is open",
			FeatureOps::FeatureName(feature),
			base ? FeatureOps::FeatureName(base) : std::string("<nothing>"));
	}
	void ShapeHelper::restoreFeature()
	{
		if (!mInternal->rolledBack) {
			return;
		}
		mInternal->rolledBack = false;
		const FeatureRef feature = getFeature();
		if (!feature) {
			return;
		}
		const FeatureRef base = FeatureOps::BaseFeature(feature);
		if (base && !mInternal->baseWasActive) {
			FeatureEntity::SetActive(base, false);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(base));
		}
		if (mInternal->featureWasActive && !FeatureEntity::IsActive(feature)) {
			FeatureEntity::SetActive(feature, true);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(feature));
		}
	}
	void ShapeHelper::setFeature(FeatureRef feature)
	{
		mInternal->feature = feature;
		rollBackToBase();
	}
	FeatureRef ShapeHelper::getFeature()
	{
		return mInternal->feature ;
	}
	void ShapeHelper::setFeatureSubValues(const std::vector<std::string>& subValues)
	{
		FeatureOps::SetSubValues(mInternal->feature, subValues);
		//mInternal->feature->setsubValues;
	}
	void ShapeHelper::onSelectAny()
	{
		ZoneScoped;
		// A pick carries the feature reference the task stores, not a shape: a face or an
		// edge picked in the viewport is a name ("Face_3", "Edge_1") on a feature. Only a task
		// that needs a derived value asks the geometry backend for it, asynchronously.
		PickReference pick;
		if (!ViewTool::getSelectedPickReference(pick))
		{
			return;
		}
		switch (pick.kind)
		{
		case PickKind::Edge:
			onSelectEdge(pick);
			break;
		case PickKind::Face:
			onSelectFace(pick);
			break;
		case PickKind::Vertex:
			onSelectVertex(pick);
			break;
		default:
			break;
		}
	}
	void ShapeHelper::onSelectEdge(const PickReference& p_edge)
	{
		(void)p_edge;
	}
	void ShapeHelper::onSelectFace(const PickReference& p_face)
	{
		(void)p_face;
	}
	void ShapeHelper::onSelectVertex(const PickReference& p_vertex)
	{
		(void)p_vertex;
	}
	void ShapeHelper::setGenerateShapeName(const char* name)
	{
		mInternal->name = name;
	}
	void ShapeHelper::getUpToFace(Part::TopoShape& upToFace, const Part::TopoShape& support, const Part::TopoShape& sketchshape, const std::string& method, gp_Dir& dir)
	{
		// The algorithm that used to live here (cut the sketch through the support, pick the
		// nearest/farthest face, validate the face) is a geometry backend query now, so no
		// OCCT algorithm runs on the UI thread. The backend returns the face to use and the
		// direction it settled on (for the other methods it may have flipped the direction);
		// geometry errors are rethrown unchanged as the same Base::ValueError messages.
		const Geometry::GeometryResult result = GeometryService::Get().TakeResult(
			GeometryService::Get().ComputeUpToFace(
				upToFace.getShape(),
				support.getShape(),
				sketchshape.getShape(),
				method,
				Maths::FVector3{ static_cast<float>(dir.X()), static_cast<float>(dir.Y()),
					static_cast<float>(dir.Z()) }));
		if (!result.ok || !result.hasShape || result.shape.isNull()) {
			// The backend throws for every geometry error; this only guards a silent empty
			// result so the caller never receives a null face.
			throw Base::ValueError("SketchBased: Up to face: No face found");
		}
		upToFace = result.shape;
		dir = gp_Dir(result.direction.x, result.direction.y, result.direction.z);
	}
}
