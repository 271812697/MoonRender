#include "core/ViewTool.h"
#include "core/SelectionManager.h"
#include "TopoShape.h"
#include <Core/Engine.h>
#include "Core/Global/ServiceLocator.h"
#include "renderer/Context.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapePresentation.h"
#include "renderer/SceneView.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
#include <Ecs/Scene.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/EntityInfoOps.h>
namespace MOON {
	namespace
	{
		Ecs::Scene* CurrentScene()
		{
			return GetService(Editor::Panels::SceneView).GetScene();
		}
	}

	::Ecs::Entity ViewTool::GetLatestSelectedEntity()
	{
		std::vector<SelectID> const selectIds = SelectionManager::instance().getSelect();
		if (selectIds.empty()) {
			return {};
		}
		Ecs::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			return {};
		}
		// A selection can outlive what it named - a feature that was deleted, a shape that was
		// rebuilt - so the entity is only answered while the scene still has its row.
		::Ecs::Entity const entity = selectIds.back().entity;
		return scene->GetManagers().GetEntityInfoManager().HasComponent(entity) ? entity : ::Ecs::Entity{};
	}
	bool ViewTool::getSelectedTopoShape(std::vector<Part::TopoShape>& topo)
	{
		::Ecs::Entity const entity = GetLatestSelectedEntity();
		if (entity.isNull()) {
			return false;
		}
		Ecs::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			return false;
		}
		// The leaf entities are named "Face_<index>" / "Edge_<index>" /
		// "Vertex_<index>". Anything else (the topo actor itself, a Solid_/Shell_
		// group, the AllFaces / AllEdges / AllVertices render anchors) has no single
		// sub-shape to resolve.
		const std::string name = Ecs::NameOf(*scene, entity);
		bool isFace = name.rfind("Face_", 0) == 0;
		bool isEdge = name.rfind("Edge_", 0) == 0;
		bool isVertex = name.rfind("Vertex_", 0) == 0;
		if (!isFace && !isEdge && !isVertex) {
			return false;
		}
		int childId = -1;
		try {
			// "Vertex_" carries one character more than "Face_"/"Edge_".
			childId = std::stoi(name.substr(isVertex ? 7 : 5));
		}
		catch (...) {
			return false;
		}
		// The shape handle still sits on the actor the entity is drawn through: that is the one
		// step of this walk that cannot be done on the rows (see TopoShapeHandleOf).
		for (::Ecs::Entity cur = Ecs::ParentOf(*scene, entity);
			!cur.isNull(); cur = Ecs::ParentOf(*scene, cur)) {
			if (auto* topoComp = MOON::TopoShapeHandleOf(*scene, cur)) {
				topo.push_back(topoComp->GetShapeCopy());
				if (isFace) {
					topo.push_back(topoComp->GetTopoFace(childId));
				}
				else if (isEdge) {
					topo.push_back(topoComp->GetTopoEdge(childId));
				}
				else {
					topo.push_back(topoComp->GetTopoVertex(childId));
				}
				return true;
			}

		}
		return false;
	}
	bool ViewTool::getSelectedPickReference(PickReference& p_out)
	{
		p_out = PickReference{};
		const ::Ecs::Entity entity = GetLatestSelectedEntity();
		if (entity.isNull()) {
			return false;
		}
		Ecs::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			return false;
		}
		const std::string reference = Ecs::NameOf(*scene, entity);
		const PickKind kind = PickKindOfReference(reference);
		if (kind == PickKind::None) {
			return false;
		}
		FeatureRef owner;
		for (::Ecs::Entity cur = ::Ecs::ParentOf(*scene, entity);
			!cur.isNull(); cur = ::Ecs::ParentOf(*scene, cur)) {
			const FeatureRef feature = FeatureOps::FeatureOfEntity(cur);
			if (feature) {
				owner = feature;
				break;
			}
		}
		p_out.entity = entity;
		p_out.owner = owner;
		p_out.reference = reference;
		p_out.kind = kind;
		return true;
	}
	FeatureRef ViewTool::getSelectedFeature()
	{
		return FeatureOps::FeatureOfEntity(GetLatestSelectedEntity());
	}
	bool ViewTool::getSelectedBasedFeature(
		FeatureRef& f, std::vector<std::string>& subValues)
	{
		//if use the method,we pretend that the selectids is from a Feature.
		::Ecs::Entity const entity = GetLatestSelectedEntity();
		if (entity.isNull()) {
			return false;
		}
		std::string firstReference;
		if (!GetEntityBasedFeature(entity, f, firstReference)) {
			return false;
		}
		std::vector<SelectID> const selectIds = SelectionManager::instance().getSelect();
		subValues.clear();
		subValues.reserve(selectIds.size());
		Ecs::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			return false;
		}
		for (int i = 0;i < selectIds.size();i++) {
			std::string const name = Ecs::NameOf(*scene, selectIds[i].entity);
			if (!name.empty()) {
				subValues.emplace_back(name);
			}
		}
		return true;
	}
	bool ViewTool::GetEntityBasedFeature(
		::Ecs::Entity entity,
		FeatureRef& f,
		std::string& subValue)
	{
		if (entity.isNull()) {
			return false;
		}
		Ecs::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			return false;
		}
		// The topology leaves (Face_*/Edge_*) can live at arbitrary depth below
		// the Feature (Solid/Shell groups), so walk up the whole chain instead
		// of assuming the Feature is the grandparent.
		for (::Ecs::Entity cur = Ecs::ParentOf(*scene, entity);
			!cur.isNull(); cur = Ecs::ParentOf(*scene, cur)) {
			FeatureRef feature = FeatureOps::FeatureOfEntity(cur);
			if (feature) {
				f = feature;
				subValue = Ecs::NameOf(*scene, entity);
				return true;
			}
		}
		return false;
	}
	::Ecs::Entity ViewTool::CreateTopoEntity(const Part::TopoShape& topoShape, const char* name )
	{
		Ecs::Scene* scene = CurrentScene();
		if (scene == nullptr) {
			return {};
		}
		// An entity drawn through a topology shape: the shape is the context's, keyed by entity
		// (stage C of docs/FeatureRebuild.md), so nothing here needs an editor object.
		const std::string entityName = name != nullptr ? std::string(name) : std::string("TopoShape");
		Core::Engine& engine = GetService(Editor::Core::Context).engine;
		::Ecs::Entity const entity = engine.CreateEntity(entityName, "TopoShape");
		scene->AddEntity(entity);
		if (auto* handle = MOON::TopoShapePresentation::Instance().Ensure(engine, *scene, entity, entityName)) {
			handle->GetTopoShape() = topoShape;
			handle->discretizationShape();
		}
		return entity;
	}
}
