#pragma once

// The material row of an entity, as free functions.
//
// These are what the CMaterialRenderer component used to be: a handle over the entity's
// MaterialManager row (the material instance list, the instances it owns, the user matrix and
// the visibility flags). The row is the truth - the component only mirrored it, staged it while
// the actor was out of a scene, and forwarded - so the call sites ask here instead and stage S6
// of docs/FeatureRebuild.md can delete the component. Nothing is staged: an entity that is not
// in a scene has no row.
//
// The drawable side does not go through these: the renderer reads the row straight out of the
// manager (SceneRenderer / the material passes do). These are the editor's way in.

#include <Ecs/Entity.h>
#include <Ecs/MaterialManager.h>

#include <cstdint>
#include <memory>

namespace Rendering::Data { class MaterialInstance; }
namespace Core::SceneSystem { class Scene; }

namespace Ecs
{
	/** The entity's material row, made on demand - what the component used to make when added to
	 * an actor that is in a scene.
	 * @return 0 when the entity is not in a scene. */
	MaterialManager::Instance EnsureMaterials(Core::SceneSystem::Scene& p_scene, Entity p_entity);

	/// The entity's material data, or nullptr when it has no row.
	MaterialData* MaterialsOf(Core::SceneSystem::Scene& p_scene, Entity p_entity);

	/// The instance drawn at p_index, or nullptr.
	::Rendering::Data::MaterialInstance* MaterialAtIndex(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		uint8_t p_index);

	void SetMaterialInstanceAtIndex(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		uint8_t p_index,
		std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance);

	/// Points every slot at p_material (the instance stays owned by the caller).
	void FillWithMaterial(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		::Rendering::Data::MaterialInstance& p_material);

	/// Points one slot at p_material (the instance stays owned by the caller).
	void SetMaterialAtIndex(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		uint8_t p_index,
		::Rendering::Data::MaterialInstance& p_material);

	/// Takes ownership of p_instance and points every slot at it.
	void FillWithMaterialInstance(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance);

	void RemoveMaterialAtIndex(Core::SceneSystem::Scene& p_scene, Entity p_entity, uint8_t p_index);
	void RemoveMaterialByInstance(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		::Rendering::Data::MaterialInstance& p_instance);
	void RemoveAllMaterials(Core::SceneSystem::Scene& p_scene, Entity p_entity);

	void SetVisibilityFlags(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		::Core::Rendering::EVisibilityFlags p_flags);
	::Core::Rendering::EVisibilityFlags VisibilityFlags(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity);
	bool HasVisibilityFlags(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		::Core::Rendering::EVisibilityFlags p_flags);

	void SetUserMatrixElement(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		uint32_t p_row,
		uint32_t p_column,
		float p_value);
	float UserMatrixElement(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		uint32_t p_row,
		uint32_t p_column);
}
