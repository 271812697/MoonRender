#include "editor/UI/TaskPanel/ShapeHelper.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "TopoShape.h"
#include "core/EcsContext.h"
#include "core/FeatureEntity.h"
#include "core/component/TopoShapeView.h"
#include "core/component/TopoShapePresentation.h"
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
#include <GProp_GProps.hxx>
#include <BRepGProp.hxx>
#include <gp_Lin.hxx>
#include <gce_MakeLin.hxx>
#include <BRepIntCurveSurface_Inter.hxx>
#include <gce_MakeDir.hxx>
#include <TopoDS.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepExtrema_DistShapeShape.hxx>
namespace MOON {
	struct cutTopoShapeFaces
	{
		Part::TopoShape face;
		double distsq;
	};
	std::vector<cutTopoShapeFaces> findAllFacesCutBy(
		const Part::TopoShape& shape,
		const Part::TopoShape& face,
		const gp_Dir& dir
	)
	{
		// Find the centre of gravity of the face
		GProp_GProps props;
		BRepGProp::SurfaceProperties(face.getShape(), props);
		gp_Pnt cog = props.CentreOfMass();

		// create a line through the centre of gravity
		gp_Lin line = gce_MakeLin(cog, dir);

		// Find intersection of line with all faces of the shape
		std::vector<cutTopoShapeFaces> result;
		BRepIntCurveSurface_Inter mkSection;
		// TODO: Less precision than Confusion() should be OK?

		for (mkSection.Init(shape.getShape(), line, Precision::Confusion()); mkSection.More();
			mkSection.Next()) {
			gp_Pnt iPnt = mkSection.Pnt();
			double dsq = cog.SquareDistance(iPnt);

			if (dsq < Precision::Confusion()) {
				continue;  // intersection with original face
			}

			// Find out which side of the original face the intersection is on
			gce_MakeDir mkDir(cog, iPnt);
			if (!mkDir.IsDone()) {
				continue;  // some error (appears highly unlikely to happen, though...)
			}

			if (mkDir.Value().IsOpposite(dir, Precision::Confusion())) {
				continue;  // wrong side of face (opposite to extrusion direction)
			}

			cutTopoShapeFaces newF;
			newF.face = mkSection.Face();
			newF.face.mapSubElement(shape);
			newF.distsq = dsq;
			result.push_back(newF);
		}

		return result;
	}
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
		Feature* feature = nullptr;
	private:
		friend ShapeHelper;
		ShapeHelper* self = nullptr;
		
		
		// 预览用的实体（形状由 EcsContext 按 entity 持有，见 docs/FeatureRebuild.md 阶段 C）
		Part::TopoShape m_previewShape;
		Part::TopoShape m_generateShape;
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
	ShapeHelper::ShapeHelper(Feature* feature):mInternal(new Internal(this))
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
		Feature* feature = mInternal->feature;
		if (mInternal->rolledBack && feature != nullptr) {
			const std::vector<Feature*>& features
				= FeatureBody::Active()->getFeatures();
			if (std::find(features.begin(), features.end(), feature) != features.end()) {
				restoreFeature();
			}
		}
		delete mInternal;
	}
	void ShapeHelper::previewShape()
	{
		ZoneScoped;
		auto feature=getFeature();
		if (feature) {
			// Through the operation table (feature/FeatureOps.h), like the recompute of a
			// chain: a preview is the same build, just not committed.
			if (FeatureOps::Execute(*feature)) {
				mInternal->m_previewShape = feature->getPreviewShape();
				auto& view = GetService(Editor::Panels::SceneView);
				auto scene = view.GetScene();
				Core::Engine& engine = GetService(Editor::Core::Context).engine;
				if (mInternal->m_previewEntity.isNull()) {
					// One preview entity at a time: an old one from a previous panel goes.
					::Ecs::Entity const stale = scene->FindEntityByName("TopoShapePreview");
					if (!stale.isNull()) {
						Core::SceneSystem::DestroyEntityTree(engine, *scene, stale);
						TopoShapePresentation::Instance().Release(stale);
						EcsContext::Instance().GetTopoShapeManager().Remove(stale);
					}
					mInternal->m_previewEntity =
						engine.CreateEntity("TopoShapePreview", "TopoShape");
					scene->AddEntity(mInternal->m_previewEntity);
				}
				// Preview shapes use a transient entity's CTopoShape row, never the feature
				// entity's committed row and never a second shape owned by the view.
				EcsContext::Instance().GetTopoShapeManager().Attach(
					mInternal->m_previewEntity, mInternal->m_previewShape);
				auto* topoComp = MOON::TopoShapePresentation::Instance().Ensure(
					engine, *scene, mInternal->m_previewEntity, "TopoShapePreview");
				if (topoComp == nullptr) {
					CORE_ERROR("[ShapeHelper] the preview shape could not be made");
					return;
				}
				topoComp->SyncShape();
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
			}
			else
			{
				CORE_ERROR("Generate Shape failed");
			}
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
				if (FeatureOps::FeatureOfEntity(entity) != nullptr
					&& entity != FeatureEntity::EntityOf(*feature)) {
					// Same flag on the descendants as Actor::SetActive used to write (stage C).
					::Ecs::SetActiveRecursive(*scene, entity, false);
					GetTreeViewSync.Update(entity);
				}
			}
			// The feature this panel belongs to is the tip again: it was taken out of
			// the scene while the panel was open (see rollBackToBase).
			if (!FeatureEntity::IsActive(*feature)) {
				FeatureEntity::SetActive(*feature, true);
				GetTreeViewSync.Update(FeatureEntity::EntityOf(*feature));
			}
			mInternal->rolledBack = false;
			feature->makeDone();
			// makeDone() committed the pending result to TopoShapeManager; the presentation
			// layer rebuilds its view from that entity's CTopoShape row.
			FeatureEntity::RefreshPresentation(*feature);
			//clear preview
			const ::Ecs::Entity preview = scene->FindEntityByName("TopoShapePreview");
			if (!preview.isNull()) {
				GetTreeViewSync.Remove(preview);
				Core::SceneSystem::DestroyEntityTree(
					GetService(Editor::Core::Context).engine, *scene, preview);
				TopoShapePresentation::Instance().Release(preview);
				EcsContext::Instance().GetTopoShapeManager().Remove(preview);
			}
		}
	}
	void ShapeHelper::clearPreviewShape()
	{
		restoreFeature();
		// A cancelled panel leaves the feature with the shape its last preview
		// computed, and that one is the raw result. Refining it here keeps it like
		// every committed one instead of leaving a seam until the next recompute.
		Feature* feature = getFeature();
		if (feature != nullptr) {
			const std::vector<Feature*>& features
				= FeatureBody::Active()->getFeatures();
			if (std::find(features.begin(), features.end(), feature) != features.end()) {
				feature->refineResultShape();
				// Discretizing again is what puts the merged faces on screen: the
				// topology tree that is drawn was built from the raw shape.
				FeatureOps::RefreshShapeDisplay(*feature);
			}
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
			TopoShapePresentation::Instance().Release(preShape);
			EcsContext::Instance().GetTopoShapeManager().Remove(preShape);
		}
	}
	void ShapeHelper::rollBackToBase()
	{
		Feature* feature = getFeature();
		if (feature == nullptr || mInternal->rolledBack) {
			return;
		}
		// A feature that was never built has nothing in the scene, so there is nothing
		// to take out of it - and everything below it is still on screen, which is
		// exactly what the picks have to land on.
		if (FeatureOps::FeatureShape(*feature).isNull()) {
			return;
		}
		mInternal->featureWasActive = FeatureEntity::IsActive(*feature);
		if (mInternal->featureWasActive) {
			FeatureEntity::SetActive(*feature, false);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(*feature));
		}
		Feature* base = feature->getBaseFeature();
		mInternal->baseWasActive = base != nullptr && FeatureEntity::IsActive(*base);
		if (base != nullptr && !mInternal->baseWasActive) {
			FeatureEntity::SetActive(*base, true);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(*base));
		}
		mInternal->rolledBack = true;
		CORE_INFO(
			"[ShapeHelper] {0}: the tip is rolled back to '{1}' while its panel is open",
			feature->GetName(),
			base != nullptr ? base->GetName() : "<nothing>");
	}
	void ShapeHelper::restoreFeature()
	{
		if (!mInternal->rolledBack) {
			return;
		}
		mInternal->rolledBack = false;
		Feature* feature = getFeature();
		if (feature == nullptr) {
			return;
		}
		Feature* base = feature->getBaseFeature();
		if (base != nullptr && !mInternal->baseWasActive) {
			FeatureEntity::SetActive(*base, false);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(*base));
		}
		if (mInternal->featureWasActive && !FeatureEntity::IsActive(*feature)) {
			FeatureEntity::SetActive(*feature, true);
			GetTreeViewSync.Update(FeatureEntity::EntityOf(*feature));
		}
	}
	void ShapeHelper::setFeature(Feature* feature)
	{
		mInternal->feature = feature;
		rollBackToBase();
	}
	Feature* ShapeHelper::getFeature()
	{
		return mInternal->feature ;
	}
	void ShapeHelper::setFeatureSubValues(const std::vector<std::string>& subValues)
	{
		mInternal->feature->setSubValues(subValues);
		//mInternal->feature->setsubValues;
	}
	Part::TopoShape& ShapeHelper::getPreviewShape()
	{
		return mInternal->m_previewShape;
	}

	void ShapeHelper::onSelectAny()
	{
		ZoneScoped;
		std::vector<Part::TopoShape>shapes;
		ViewTool::getSelectedTopoShape(shapes);
		// getSelectedTopoShape() pushes the whole shape first and the picked
		// sub-shape second, so both entries are needed here.
		if (shapes.size() >= 2) {
			if (shapes[1].getShape().ShapeType() == TopAbs_ShapeEnum::TopAbs_EDGE) {
				CORE_INFO("TopAbs_EDGE selected");
				onSelectEdge(shapes);
			}
			else if (shapes[1].getShape().ShapeType() == TopAbs_ShapeEnum::TopAbs_FACE)
			{
				CORE_INFO("TopAbs_FACE selected");
				onSelectFace(shapes);
			}
			else if (shapes[1].getShape().ShapeType() == TopAbs_ShapeEnum::TopAbs_VERTEX)
			{
				CORE_INFO("TopAbs_VERTEX selected");
				onSelectVertex(shapes);
			}
		}
	}
	void ShapeHelper::onSelectEdge(const std::vector<Part::TopoShape>& edge)
	{
	}
	void ShapeHelper::onSelectFace(const std::vector<Part::TopoShape>& face)
	{
	}
	void ShapeHelper::onSelectVertex(const std::vector<Part::TopoShape>& vertex)
	{
	}
	void ShapeHelper::setGenerateShapeName(const char* name)
	{
		mInternal->name = name;
	}
	void ShapeHelper::getUpToFace(Part::TopoShape& upToFace, const Part::TopoShape& support, const Part::TopoShape& sketchshape, const std::string& method, gp_Dir& dir)
	{
		if ((method == "UpToLast") || (method == "UpToFirst")) {
			std::vector<cutTopoShapeFaces> cfaces
				= findAllFacesCutBy(support, sketchshape, dir);
			if (cfaces.empty()) {
				throw Base::ValueError("SketchBased: No faces found in this direction");
			}

			// Find nearest/furthest face
			std::vector<cutTopoShapeFaces>::const_iterator it, it_near, it_far;
			it_near = it_far = cfaces.begin();
			for (it = cfaces.begin(); it != cfaces.end(); it++) {
				if (it->distsq > it_far->distsq) {
					it_far = it;
				}
				else if (it->distsq < it_near->distsq) {
					it_near = it;
				}
			}
			upToFace = (method == "UpToLast" ? it_far->face : it_near->face);
		}
		else if (findAllFacesCutBy(upToFace, sketchshape, dir).empty()) {
			dir = -dir;
		}

		if (upToFace.shapeType(true) != TopAbs_FACE) {
			if (!upToFace.hasSubShape(TopAbs_FACE)) {
				throw Base::ValueError("SketchBased: Up to face: No face found");
			}
			upToFace = upToFace.getSubTopoShape(TopAbs_FACE, 1);
		}

		TopoDS_Face face = TopoDS::Face(upToFace.getShape());

		// Check that the upToFace does not intersect the sketch face and
		// is not parallel to the extrusion direction
		BRepAdaptor_Surface adapt(face);

		if (adapt.GetType() == GeomAbs_Plane) {
			if (dir.IsNormal(adapt.Plane().Axis().Direction(), Precision::Confusion())) {
				throw Base::ValueError(
					"SketchBased: Up to face: Must not be parallel to extrusion direction!"
				);
			}
		}

		// We must measure from sketchshape, not supportface, here
		BRepExtrema_DistShapeShape distSS(sketchshape.getShape(), face);
		if (distSS.Value() < Precision::Confusion()) {
			throw Base::ValueError("SketchBased: Up to face: Must not intersect sketch!");
		}
	}
}
