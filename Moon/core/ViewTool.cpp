#include "core/ViewTool.h"
#include "core/SelectionManager.h"
#include "TopoShape.h"
#include "Core/Global/ServiceLocator.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapeActor.h"
#include "renderer/SceneView.h"
#include "feature/Feature.h"
#include "feature/FeatureOps.h"
namespace MOON {
	Core::ECS::Actor* ViewTool::getLastestActorSelected()
	{
		std::vector<SelectID> selectIds = SelectionManager::instance().getSelect();
		if (!selectIds.empty()) {
			auto& view = GetService(Editor::Panels::SceneView);
			auto scene = view.GetScene();
			auto actor = scene->GetActor(selectIds.back().entity);
			return actor;
		}
		return nullptr;
	}
	bool ViewTool::getSelectedTopoShape(std::vector<Part::TopoShape>& topo)
	{
		Core::ECS::Actor* actor =getLastestActorSelected();
		if (!actor) {
			return false;
		}
		// The leaf actors are named "Face_<index>" / "Edge_<index>" /
		// "Vertex_<index>". Anything else (the topo actor itself, a Solid_/Shell_
		// group, the AllFaces / AllEdges / AllVertices render anchors) has no single
		// sub-shape to resolve.
		const std::string& name = actor->GetName();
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
		//in fact indexName is not right to use to get the ref shape!
		for (Core::ECS::Actor* cur = actor->HasParent() ? actor->GetParent() : nullptr;
			cur; cur = cur->HasParent() ? cur->GetParent() : nullptr) {
			if (cur->HasComponent("CTopoShape")) {
				auto topoComp = cur->GetComponent<::Core::ECS::Components::CTopoShape>();
				topo.push_back(topoComp->GetTopoShape());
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
	Feature* ViewTool::getSelectedFeature()
	{
		Core::ECS::Actor* actor = getLastestActorSelected();
		if (!actor) {
			return nullptr;
		}
		// Through the row, not a cast: a feature is its entity, and the actor is only how it is
		// drawn (see docs/FeatureRebuild.md §4b).
		return FeatureOps::FeatureOfEntity(actor->GetEntity());
	}
	bool ViewTool::getSelectedBasedFeature(Feature*&f,std::vector<std::string>&subValues)
	{
		//if use the method,we pretend that the selectids is from a Feature.
		Core::ECS::Actor* actor = getLastestActorSelected();
		if (!actor) {
			return false;
		}
		std::string firstReference;
		if (!getActorBasedFeature(actor, f, firstReference)) {
			return false;
		}
		std::vector<SelectID> selectIds = SelectionManager::instance().getSelect();
		subValues.clear();
		subValues.reserve(selectIds.size());
		auto& view = GetService(Editor::Panels::SceneView);
		auto scene = view.GetScene();
		for (int i = 0;i < selectIds.size();i++) {
			auto tempActor = scene->GetActor(selectIds[i].entity);
			if (tempActor) {
				subValues.emplace_back(tempActor->GetName());
			}
		}
		return true;
	}
	bool ViewTool::getActorBasedFeature(
		Core::ECS::Actor* actor,
		Feature*& f,
		std::string& subValue)
	{
		if (!actor) {
			return false;
		}
		// The topology leaves (Face_*/Edge_*) can live at arbitrary depth below
		// the Feature (Solid/Shell groups), so walk up the whole chain instead
		// of assuming the Feature is the grandparent.
		for (Core::ECS::Actor* cur = actor->HasParent() ? actor->GetParent() : nullptr;
			cur; cur = cur->HasParent() ? cur->GetParent() : nullptr) {
			Feature* feature = FeatureOps::FeatureOfEntity(cur->GetEntity());
			if (feature) {
				f = feature;
				subValue = actor->GetName();
				return true;
			}
		}
		return false;
	}
	 Core::ECS::Actor* ViewTool::createTopoActor(const Part::TopoShape& topoShape, const char* name )
	{

		auto topoActor = new TopoActor( std::string(name), "TopoShape", false);
		const auto& topoComp = topoActor->GetComponent<Core::ECS::Components::CTopoShape>();
		Part::TopoShape& topo = topoComp->GetTopoShape();
		topo = topoShape;
		topoComp->discretizationShape();
		return topoActor;
	}
}
