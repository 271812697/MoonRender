#include <Ecs/EntityInfoOps.h>
#include "renderer/Context.h"

#include "editor/UI/TreeViewPanel/treesync.h"
#include "core/component/CTopoShape.h"
#include <Core/Engine.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/SceneSystem/SceneUtils.h>
#include "Feature.h"
#include "core/EcsContext.h"
#include <Ecs/Scene.h>
#include "feature/FeatureType.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "feature/SubShapeRef.h"
#include "Sketcher/SketcherObj.h"
#include "Sketcher/SketcherObjManager.h"
#include "TopoShape.h"
#include "MappedName.h"
#include "IndexedName.h"
#include "core/log.h"
#include <Standard_Failure.hxx>
#include <algorithm>

namespace MOON {
	Feature::Feature(const std::string& p_name,  const std::string& tag)
	{
		// The render object first (stage S4, docs/FeatureRebuild.md): a plain anchor actor, which
		// makes the entity, the CTopoShape and the three render anchors, and enters the scene.
		// From here on the feature *is* that entity and its rows; the actor is only how the shape
		// is drawn, and it is deleted with the feature.
		auto& context = GetService(Editor::Core::Context);
		m_scene = context.sceneManager.GetCurrentScene();
		m_engine = &context.engine;
		if (m_scene != nullptr) {
			// The feature is an entity of the scene, drawn through a topology shape the context owns
			// (stage C of docs/FeatureRebuild.md): what the TopoActor used to be is this pair - the
			// entity and its shape.
			m_entity = m_engine->CreateEntity(p_name, tag);
			m_scene->AddEntity(m_entity);
			MOON::EcsContext::Instance().EnsureTopoShape(*m_engine, *m_scene, m_entity, p_name);
		}

		// A feature is made into the body that is active, and hangs under that body's
		// node in the scene: that is what lets a scene hold several bodies without every
		// panel having to be told which one it is editing.
		m_body = FeatureBody::Active();
		if (m_body != nullptr) {
			m_body->addFeature(this);
			if (::Ecs::Entity const bodyNode = m_body->GetEntity(); !bodyNode.isNull()) {
				::Ecs::SetParent(*m_scene, m_entity, bodyNode);
			}
		}
		else {
			CORE_WARN(
				"[Feature] {0} was made without a body, so it belongs to no chain", p_name);
		}
		MirrorToFeatureData();
	}
	Feature::~Feature()
	{
		// The row is the manager's and holds no pointer into this object (see
		// feature/FeatureData.h): it is released by Gc or when the manager goes. It is not
		// destroyed here on purpose - a feature can be torn down while the editor's context
		// is already going, and the EcsContext singleton's destruction order is not
		// specified, so reaching for it from a destructor is a crash at exit.
		//
		// The render object goes with the entity - unless RemoveFromScene() already took it (the call
		// sites remove and then delete). A pointer the scene no longer shows is not followed: a body
		// node going away deletes the actors that hang under it, and that includes this one.
		if (m_scene != nullptr && m_engine != nullptr && m_scene->HasEntity(m_entity)) {
			Core::SceneSystem::DestroyEntityTree(*m_engine, *m_scene, m_entity);
		}
		if (m_body != nullptr) {
			m_body->removeFeature(this);
			m_body = nullptr;
		}
	}

	// ---- the entity's rows, asked rather than copied -----------------------------------
	const std::string& Feature::GetName() const
	{
		if (m_scene != nullptr) {
			::Ecs::EntityInfoManager& infos = m_scene->GetManagers().GetEntityInfoManager();
			if (infos.HasComponent(m_entity)) {
				return infos.GetName(m_entity);
			}
		}
		// Out of the scene there is no row, and a feature keeps no copy of its own name on
		// purpose: a second copy is what a rename leaves stale (docs/FeatureRebuild.md §4b.11).
		static const std::string kNoName;
		return kNoName;
	}

	const std::string& Feature::GetTag() const
	{
		if (m_scene != nullptr) {
			::Ecs::EntityInfoManager& infos = m_scene->GetManagers().GetEntityInfoManager();
			if (infos.HasComponent(m_entity)) {
				return infos.GetTag(m_entity);
			}
		}
		static const std::string kNoTag;
		return kNoTag;
	}

	void Feature::SetName(const std::string& p_name)
	{
		// One write path for the identity (feature/FeatureOps.h): a call site that goes through
		// here and one that calls the free function write exactly the same row.
		FeatureOps::SetFeatureName(*this, p_name);
	}

	void Feature::SetTag(const std::string& p_tag)
	{
		FeatureOps::SetFeatureTag(*this, p_tag);
	}

	bool Feature::IsSelfActive() const
	{
		if (m_scene == nullptr) {
			return true;
		}
		return m_scene->GetManagers().GetEntityInfoManager().IsActiveSelf(m_entity);
	}

	bool Feature::IsActive() const
	{
		if (m_scene == nullptr) {
			return true;
		}
		// The row walks the ancestor chain itself (Ecs::EntityInfoManager::IsActive), so the
		// effective flag does not need the actor either.
		return m_scene->GetManagers().GetEntityInfoManager().IsActive(m_entity);
	}

	void Feature::SetActive(bool p_active)
	{
		if (m_scene == nullptr) {
			return;
		}
		// Recursively: the three render anchors below this entity carry the flag that takes the shape
		// off screen - what Actor::SetActive did for the feature's actor (stage C of
		// docs/FeatureRebuild.md).
		::Ecs::SetActiveRecursive(*m_scene, m_entity, p_active);
	}

	void Feature::RemoveFromScene()
	{
		// Out of the scene: every call site is on its way to deleting the feature (a cancel that
		// drops a feature, a chain being removed, a document being closed), and what hangs under
		// the entity - the three render anchors and the topology entities - goes with it.
		GetTreeViewSync.Remove(m_entity);
		if (m_scene != nullptr && m_engine != nullptr && m_scene->HasEntity(m_entity)) {
			// The shape goes with the entity: the engine tells the context, which releases it
			// (stage C of docs/FeatureRebuild.md).
			Core::SceneSystem::DestroyEntityTree(*m_engine, *m_scene, m_entity);
		}
	}
	void Feature::forgetBody()
	{
		// The body is the one going away here, not this feature: there is nothing of the
		// body left to unlist from, and nothing of it is touched.
		m_body = nullptr;
		MirrorToFeatureData();
	}
	bool Feature::execute()
	{
		// A shape of its own is not in the document - the file it was read from is - so a
		// feature that has a file and no shape reads it again: that is what an opened
		// document finds. A shape that is already there is left alone, because reading a
		// STEP file is far too expensive to do on every recompute. Everything else (a
		// feature whose operation is dispatched by type, see FeatureOps::Execute) never
		// reaches this: it has no shape to import.
		if (m_sourcePath.empty() || !FeatureOps::FeatureShape(*this).isNull()) {
			return true;
		}
		try
		{
			FeatureOps::FeatureShape(*this).importStep(m_sourcePath.c_str());
		}
		catch (Base::Exception& e)
		{
			CORE_ERROR("[Import] {0} could not be read from {1}: {2}", GetName(), m_sourcePath, e.what());
			return false;
		}
		catch (Standard_Failure& e)
		{
			CORE_ERROR("[Import] {0} could not be read from {1}: {2}", GetName(), m_sourcePath, e.GetMessageString());
			return false;
		}
		return true;
	}

	Feature* Feature::getBaseFeature()
	{
		// The link is an entity in the row (FeatureData::base). The member is the fallback:
		// a feature can be out of the scene while a task panel has it rolled back, and then
		// its id resolves to nothing - and while the two are kept in step, a mutation that
		// forgot to mirror must not be able to change what the chain means.
		FeatureData* data = GetEcsContext.GetFeatureManager().Find(GetEntity());
		if (data == nullptr || data->base.isNull()) {
			return m_baseFeature;
		}
		// The link is resolved as "which feature is this entity", not "which actor is it" (see
		// FeatureOps::FeatureOfEntity): a feature is its entity and its rows, and after stage S4
		// the actor behind an entity is only how it is drawn.
		if (Feature* base = FeatureOps::FeatureOfEntity(data->base)) {
			return base;
		}
		return m_baseFeature;
	}

	FeatureBody* Feature::getBody()
	{
		FeatureData* data = GetEcsContext.GetFeatureManager().Find(GetEntity());
		if (data == nullptr || data->body.isNull()) {
			return m_body;
		}
		if (FeatureBody* body = FeatureBody::OfEntity(data->body)) {
			return body;
		}
		return m_body;
	}

	Feature* Feature::resolveLink(::Ecs::Entity p_entity) const
	{
		if (p_entity.isNull()) {
			return nullptr;
		}
		// By entity, through the bodies (see getBaseFeature): the link says which feature, and
		// that no longer means "which actor".
		return FeatureOps::FeatureOfEntity(p_entity);
	}

	bool Feature::resolveLinks(
		const std::vector<::Ecs::Entity>& p_entities,
		std::vector<Feature*>& p_out) const
	{
		p_out.clear();
		p_out.reserve(p_entities.size());
		for (const ::Ecs::Entity entity : p_entities) {
			if (Feature* feature = resolveLink(entity)) {
				p_out.push_back(feature);
			}
		}
		// Fewer resolved than the list holds means one of them is not alive any more - an
		// aggregate that lost an entry is not the list the user built, so the caller is told
		// to fall back to its member (see FeatureBody::getFeatures, same rule).
		return p_out.size() == p_entities.size();
	}

	const FeatureBody* Feature::getBody() const
	{
		FeatureData* data = GetEcsContext.GetFeatureManager().Find(GetEntity());
		if (data == nullptr || data->body.isNull()) {
			return m_body;
		}
		if (FeatureBody* body = FeatureBody::OfEntity(data->body)) {
			return body;
		}
		return m_body;
	}

	FeatureData* Feature::Data()
	{
		MOON::EcsManager<FeatureData>& features = GetEcsContext.GetFeatureManager();
		const ::Ecs::Entity entity = GetEntity();
		if (!features.HasComponent(entity)) {
			features.Create(entity);
		}
		return features.Find(entity);
	}

	void Feature::MirrorToFeatureData()
	{
		MOON::EcsManager<FeatureData>& features = GetEcsContext.GetFeatureManager();
		const ::Ecs::Entity entity = GetEntity();
		if (!features.HasComponent(entity)) {
			features.Create(entity);
		}
		FeatureData& data = features.GetData(features.GetInstance(entity));

		// The document's type name is the dispatch key of the whole system (see
		// feature/FeatureType.h): one place decides it, not the writer of the file.
		const char* type = FeatureTypeOf(this);
		data.type = type != nullptr ? type : "";

		// No name/tag are mirrored: the identity lives in the scene's Ecs::EntityInfoManager,
		// keyed by this entity, and is read and written through FeatureOps::FeatureName/Tag
		// (see FeatureData.h - a copy here would be a second truth a rename leaves stale).

		// Links are entities, not pointers: a reference to a feature that has been deleted
		// reads as "no longer alive" instead of pointing at freed memory (see FeatureData.h).
		data.base = m_baseFeature != nullptr ? m_baseFeature->GetEntity() : ::Ecs::Entity{};
		data.body = m_body != nullptr ? m_body->GetEntity() : ::Ecs::Entity{};

		data.subValues = subValues;
		data.referenceNames = m_referenceNames;

		// Where an imported shape came from: a document cannot write a shape, it writes the
		// file it was read from. Only the imported features carry a path, so the empty string
		// is what every other feature writes (see Feature::execute).
		data.sourcePath = m_sourcePath;
	}
	Part::TopoShape Feature::getWorldTopoShape()
	{
		// Read by entity (feature/FeatureOps.h), not off the actor: the shape is a row, and that
		// is what stage S4 of docs/FeatureRebuild.md is moving every consumer onto.
		Part::TopoShape shape = FeatureOps::FeatureShape(*this);
		if (shape.isNull()) {
			return shape;
		}
		applyWorldTransform(*this, shape);
		return shape;
	}
	void Feature::applyWorldTransform(Feature& p_feature, Part::TopoShape& p_shape)
	{
		if (p_shape.isNull()) {
			return;
		}
		// Nothing to do while the feature sits where it was built, which is the common
		// case: only a pose the user gave it changes what a consumer has to see.
		//
		// What is applied is the pose the feature has *inside its body* - its own
		// transform, the node of the body being the frame the chain lives in - and not
		// its full world matrix. The placement of the body belongs to the body as a
		// whole: the features hang under that node, so drawing, picking and the camera
		// follow it by themselves. A chain that baked it into the shapes it hands on
		// would see it twice - once in the shape every feature passes up, once again
		// when that shape is drawn through the actor matrices - and a feature that had
		// been rotated or moved as a whole would tear the chain apart. For a body left
		// at the origin (the common case) the two matrices are one and the same.
		// The pose comes from the entity's transform row now (FeatureOps::FeatureLocalMatrix), not
		// from the actor: see stage S4 in docs/FeatureRebuild.md.
		const Maths::FMatrix4 local = FeatureOps::FeatureLocalMatrix(p_feature);
		bool identity = true;
		for (int i = 0; i < 16 && identity; ++i) {
			const float expected = (i % 5 == 0) ? 1.0f : 0.0f;
			identity = std::abs(local.data[i] - expected) < 1.0e-6f;
		}
		if (identity) {
			return;
		}

		const Base::Matrix4D matrix(
			local.data[0], local.data[1], local.data[2], local.data[3],
			local.data[4], local.data[5], local.data[6], local.data[7],
			local.data[8], local.data[9], local.data[10], local.data[11],
			local.data[12], local.data[13], local.data[14], local.data[15]
		);
		// A rigid motion only adds a location, which keeps the mapped names of the shape
		// alive - the references downstream (and the sketch that projects them) rely on
		// them. A scaled transform needs the topology rebuilt, which checkScale handles.
		CORE_INFO(
			"[Feature] {0}: handing its shape out with the transform of the actor",
			p_feature.GetName());
		p_shape.transformShape(matrix, /*copy*/false, /*checkScale*/true);
	}
	Part::TopoShape Feature::getBaseTopoShape()
	{
		if (m_baseFeature == nullptr) {
			CORE_WARN(
				"[Feature] {0}: has no base feature to take a shape from",
				GetName());
			return Part::TopoShape();
		}
		return m_baseFeature->getWorldTopoShape();
	}
	void Feature::setResultShape(Part::TopoShape p_shape)
	{
		if (!p_shape.isNull() && !p_shape.hasElementMap()) {
			CORE_WARN(
				"[Feature] {0}: it hands on a shape without mapped names; a feature "
				"built on it can only reference its elements by index, which a "
				"recompute is free to move",
				GetName());
		}
		FeatureOps::FeatureShape(*this).setShape(p_shape);
	}
	bool Feature::isRefineActive() const
	{
		// Refining merges the coplanar faces of a solid. A sketch's shape is the face its
		// wires make, and everything built on it refers to the faces (and their mapped names)
		// of that shape; refining it rewrote them, which is why SketcherFeature switched it
		// off with an override of its own before the classes went away. The type in the row
		// is what is left to ask.
		return !FeatureOps::IsType(*this, "SketcherFeature");
	}
	void Feature::refineResultShape()
	{
		if (!isRefineActive() || FeatureOps::FeatureShape(*this).isNull()) {
			return;
		}
		// The refinement belongs to the moment the result is committed rather than to
		// execute(): a task panel drags its parameters through execute() on every mouse
		// move and only displays what comes out, so refining there would merge the
		// whole shape again and again while the panels are being dragged - and the
		// shape that is displayed is the raw one anyway. Merging is idempotent, so a
		// shape that is already refined comes out unchanged.
		try {
			Part::TopoShape& shape = FeatureOps::FeatureShape(*this);
			shape.setShape(shape.makeElementRefine());
		}
		catch (const Standard_Failure& err) {
			CORE_ERROR(
				"[Feature] {0}: the shape could not be refined ({1}); it is used as "
				"it is",
				GetName(),
				err.GetMessageString());
		}
	}
	SketcherObj* Feature::findBaseSketch()
	{
		for (Feature* f = getBaseFeature(); f != nullptr; f = f->getBaseFeature()) {
			// Through the row, not a cast: a feature built from a sketch reports the sketch's
			// object whether or not the sketch is still a class of its own (see stage S5).
			SketcherObj* sketch = FeatureOps::SketchObjectUnder(*f);
			if (sketch != nullptr) {
				return sketch;
			}
		}
		// Nothing in the chain was built from a sketch, so the one being edited is
		// the next best guess.
		return SketcherObjManager::instance().GetCurrentActiveSketcherObj();
	}
	Part::TopoShape Feature::getToolShape()
	{
		// What a pattern in its "feature" mode repeats is the material the operation added or
		// took away - a pad's prism, a sweep, a blend - and the operations cache exactly that
		// in `toolShape` (see FeatureOpsExtrude/Revolve/...::Execute). A feature that has no
		// operation of its own is a shape that came from a file, or a primitive: its whole
		// shape is its material. Everything else - a sketch, a datum, a transform feature -
		// has none, and a pattern of one is refused (see TransformHelper).
		//
		// Both halves matter: reading the *result* shape of every feature (what the single
		// Feature3D override did after stage S5, where every feature became that one class)
		// made a pattern repeat the whole body instead of the feature on it.
		if (!toolShape.isNull()) {
			return toolShape;
		}
		if (FeatureOps::IsType(*this, "Feature3D")) {
			return FeatureOps::FeatureShape(*this);
		}
		return Part::TopoShape();
	}
	Part::TopoShape Feature::resolveBaseSubShape(int p_index)
	{
		if (m_baseFeature == nullptr || p_index < 0
			|| p_index >= static_cast<int>(subValues.size())) {
			return Part::TopoShape();
		}
		// Resolve against the base as a consumer sees it - its own transform included -
		// exactly like getBaseTopoShape() does. Otherwise a face or an edge picked for a
		// profile would be the one at the position the base was built at, not the
		// position it is shown at.
		Part::TopoShape baseShape = m_baseFeature->getWorldTopoShape();
		if (baseShape.isNull()) {
			return Part::TopoShape();
		}

		if (m_referenceNames.size() < subValues.size()) {
			m_referenceNames.resize(subValues.size());
		}

		// The lookup itself lives in one place, shared with the sketch's external
		// geometry: names first, then the names without their encoding levels, and
		// only then the index. It resolves against the *base* feature, because that
		// is the shape the reference was taken from - this feature's own shape is
		// what the reference produces, so looking there would hand an element of the
		// previous result back as if it came from the base.
		return ResolveSubShapeRef(
			*m_baseFeature, subValues[p_index], m_referenceNames[p_index], GetName());
	}
	Part::TopoShape Feature::getBaseTopoFaceShape()
	{
		return resolveBaseSubShape(0);
	}
	std::vector<Part::TopoShape> Feature::getBaseTopoFaceShapes()
	{
		std::vector<Part::TopoShape> ret;
		ret.reserve(subValues.size());
		for (int i = 0; i < static_cast<int>(subValues.size()); i++) {
			ret.push_back(resolveBaseSubShape(i));
		}
		return ret;
	}
	Part::TopoShape Feature::getBaseTopoEdgeShape()
	{
		return resolveBaseSubShape(0);
	}
	std::vector<Part::TopoShape> Feature::getBaseTopoEdgeShapes()
	{
		std::vector<Part::TopoShape> ret;
		ret.reserve(subValues.size());
		for (int i = 0; i < static_cast<int>(subValues.size()); i++) {
			ret.push_back(resolveBaseSubShape(i));
		}
		return ret;
	}
	Part::TopoShape& Feature::getPreviewShape()
	{
		// The preview shape is part of the feature's row now (feature/FeatureData.h): the
		// panel builds a shape into it and the feature draws it while the panel is open.
		MOON::EcsManager<FeatureData>& features = GetEcsContext.GetFeatureManager();
		const ::Ecs::Entity entity = GetEntity();
		if (!features.HasComponent(entity)) {
			features.Create(entity);
		}
		return features.GetData(features.GetInstance(entity)).previewShape;
	}
	void Feature::makeDone()
	{
		if (!hasInTree) {
			GetTreeViewSync.Add(GetEntity());
			hasInTree = true;
		}
		// This is the commit point: OK of a task panel, the end of a recompute and
		// reading a document all come through here, and each of them has to leave the
		// shape the same way - built up to a face, with the coplanar faces it fused
		// merged into one.
		refineResultShape();
		// The render handle of the entity, not a component of this object (feature/FeatureOps.h).
		FeatureOps::RefreshShapeDisplay(*this);
		if (m_body != nullptr) {
			m_body->populateFeature(this);
		}
	}
}
