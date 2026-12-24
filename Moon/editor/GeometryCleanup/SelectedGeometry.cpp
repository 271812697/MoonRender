#include "editor/GeometryCleanup/SelectedGeometry.h"

#include "core/SelectionManager.h"
#include "core/EcsContext.h"
#include "core/component/TopoShapeManager.h"

#include <Ecs/EntityInfoOps.h>
#include <Ecs/Scene.h>

#include <vector>

namespace MOON::GeometryCleanup
{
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
		if (result.shape.isNull()) {
			result.status = ESelectedGeometryStatus::EmptyShape;
			return result;
		}
		result.status = ESelectedGeometryStatus::Ok;
		return result;
	}
}
