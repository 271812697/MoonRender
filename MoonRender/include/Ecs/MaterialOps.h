#pragma once

// The material row of an actor, as free functions.
//
// These are what the CMaterialRenderer component used to be: a handle over the entity's
// MaterialManager row (the material instance list, the instances it owns, the user matrix and
// the visibility flags). The row is the truth - the component only mirrored it, staged it while
// the actor was out of a scene, and forwarded - so the call sites ask here instead and stage S6
// of docs/FeatureRebuild.md can delete the component. Nothing is staged: an actor that is not in
// a scene has no row.
//
// The drawable side does not go through these: the renderer reads the row straight out of the
// manager (SceneRenderer / the material passes do). These are the editor's way in.

#include <Ecs/Entity.h>
#include <Ecs/MaterialManager.h>

#include <cstdint>
#include <memory>

namespace Rendering::Data { class MaterialInstance; }
namespace Core::SceneSystem { class Scene; }
namespace Core::ECS { class Actor; }

namespace Ecs
{
	/** The actor's material row, made on demand - what the component used to make when added to
	 * an actor that is in a scene.
	 * @return 0 when the actor is not in a scene. */
	MaterialManager::Instance EnsureMaterials(Core::SceneSystem::Scene& p_scene, Entity p_entity);

	/// The entity's material data, or nullptr when it has no row.
	MaterialData* MaterialsOf(Core::SceneSystem::Scene& p_scene, Entity p_entity);

	void SetMaterialInstanceAtIndex(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		uint8_t p_index,
		std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance);

	// The actor forms are what the call sites that still have an editor object use; they forward
	// (stage C of docs/FeatureRebuild.md: the rows are the truth).

	MaterialManager::Instance EnsureMaterials(Core::ECS::Actor& p_actor);

	/// The actor's material data, or nullptr when it has no row.
	MaterialData* MaterialsOf(Core::ECS::Actor& p_actor);

	void FillWithMaterial(Core::ECS::Actor& p_actor, ::Rendering::Data::MaterialInstance& p_material);
	void SetMaterialAtIndex(
		Core::ECS::Actor& p_actor,
		uint8_t p_index,
		::Rendering::Data::MaterialInstance& p_material);
	void SetMaterialInstanceAtIndex(
		Core::ECS::Actor& p_actor,
		uint8_t p_index,
		std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance);
	void FillWithMaterialInstance(
		Core::ECS::Actor& p_actor,
		std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance);

	/// The instance drawn at p_index, or nullptr.
	::Rendering::Data::MaterialInstance* MaterialAtIndex(Core::ECS::Actor& p_actor, uint8_t p_index);

	/** The instance drawn at p_index of the entity's row, or nullptr. Read-only: it does not make
	 * the row (the mutators do, see SetMaterialInstanceAtIndex). */
	::Rendering::Data::MaterialInstance* MaterialAtIndex(
		Core::SceneSystem::Scene& p_scene,
		Entity p_entity,
		uint8_t p_index);

	void RemoveMaterialAtIndex(Core::ECS::Actor& p_actor, uint8_t p_index);
	void RemoveMaterialByInstance(
		Core::ECS::Actor& p_actor,
		::Rendering::Data::MaterialInstance& p_instance);
	void RemoveAllMaterials(Core::ECS::Actor& p_actor);

	void SetVisibilityFlags(Core::ECS::Actor& p_actor, ::Core::Rendering::EVisibilityFlags p_flags);
	::Core::Rendering::EVisibilityFlags VisibilityFlags(Core::ECS::Actor& p_actor);
	bool HasVisibilityFlags(Core::ECS::Actor& p_actor, ::Core::Rendering::EVisibilityFlags p_flags);

	void SetUserMatrixElement(
		Core::ECS::Actor& p_actor,
		uint32_t p_row,
		uint32_t p_column,
		float p_value);
	float UserMatrixElement(Core::ECS::Actor& p_actor, uint32_t p_row, uint32_t p_column);
}
