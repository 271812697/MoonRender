#include "editor/GeometryCleanup/SelectedGeometry.h"

#include "core/SelectionManager.h"
#include "core/EcsContext.h"
#include "core/component/TopoShapeView.h"
#include "core/component/TopoShapeManager.h"

#include <Ecs/EntityInfoOps.h>
#include <Ecs/Scene.h>

#include <vector>

namespace MOON::GeometryCleanup
{
	namespace
	{
		bool ParseSuffix(const std::string& p_name, const char* p_prefix, int& p_index)
		{
			const std::string prefix(p_prefix);
			if (p_name.rfind(prefix, 0) != 0 || p_name.size() == prefix.size()) {
				return false;
			}
			const std::string suffix = p_name.substr(prefix.size());
			try {
				std::size_t consumed = 0;
				const int value = std::stoi(suffix, &consumed);
				if (consumed != suffix.size() || value < 0) {
					return false;
				}
				p_index = value;
				return true;
			}
			catch (...) {
				return false;
			}
		}
	}

	SelectedGeometry ResolveSelectedGeometry(::Ecs::Scene& p_scene)
	{
		SelectedGeometry result;
		const std::vector<SelectID> selected = SelectionManager::instance().getSelect();
		result.selectedCount = static_cast<int>(selected.size());
		if (selected.size() != 1) {
			result.status = ESelectedGeometryStatus::WrongSelectionCount;
			return result;
		}

		::Ecs::Entity ownerEntity;
		const CTopoShape* component = nullptr;
		for (::Ecs::Entity cur = selected.front().entity;
			!cur.isNull() && p_scene.HasEntity(cur);
			cur = ::Ecs::ParentOf(p_scene, cur)) {
			if (const CTopoShape* candidate
				= EcsContext::Instance().GetTopoShapeManager().Find(cur)) {
				ownerEntity = cur;
				component = candidate;
				break;
			}
		}
		if (component == nullptr) {
			result.status = ESelectedGeometryStatus::NoShapeComponent;
			return result;
		}

		result.entityName = ::Ecs::NameOf(p_scene, ownerEntity);
		result.entity = ownerEntity;
		if (result.entityName.empty()) {
			result.entityName = "<unnamed>";
		}
		result.revision = component->GetRevision();
		result.shape = component->GetTopoShape();
		result.displayShape = result.shape;
		result.selectedEntity = selected.front().entity;
		result.selectedEntityName = ::Ecs::NameOf(p_scene, result.selectedEntity);
		if (result.selectedEntityName.empty()) {
			result.selectedEntityName = "<unnamed>";
		}
		if (result.shape.isNull()) {
			result.status = ESelectedGeometryStatus::EmptyShape;
			return result;
		}

		// A topology leaf such as Face_3 / Edge_2 / Vertex_7 is an Entity in its own right
		// but carries no CTopoShape row. Resolve it against the owner shape so the structure
		// viewer displays the selected sub-shape rather than the whole root shape.
		if (result.selectedEntity.getId() != ownerEntity.getId()) {
			int index = -1;
			Core::ECS::Components::TopoShapeView* view
				= TopoShapeHandleOf(p_scene, ownerEntity);
			Part::TopoShape subShape;
			if (ParseSuffix(result.selectedEntityName, "Face_", index)) {
				subShape = view != nullptr
					? view->GetTopoFace(index)
					: result.shape.getSubTopoShape(TopAbs_FACE, index + 1);
			}
			else if (ParseSuffix(result.selectedEntityName, "Edge_", index)) {
				// "Edge_i" is the discretized line child index, not the raw TopExp index.
				if (view != nullptr) {
					subShape = view->GetTopoEdgeByChildIndex(index);
				}
			}
			else if (ParseSuffix(result.selectedEntityName, "Vertex_", index)) {
				subShape = view != nullptr
					? view->GetTopoVertex(index)
					: result.shape.getSubTopoShape(TopAbs_VERTEX, index + 1);
			}
			else if (ParseSuffix(result.selectedEntityName, "Solid_", index)) {
				subShape = result.shape.getSubTopoShape(TopAbs_SOLID, index + 1);
			}
			else if (ParseSuffix(result.selectedEntityName, "Shell_", index)) {
				subShape = result.shape.getSubTopoShape(TopAbs_SHELL, index + 1);
			}
			if (!subShape.isNull()) {
				result.displayShape = subShape;
			}
		}
		result.status = ESelectedGeometryStatus::Ok;
		return result;
	}
}
