#include <Ecs/MaterialOps.h>

#include <Core/ECS/Actor.h>
#include <Core/SceneSystem/Scene.h>

#include <Rendering/Data/MaterialInstance.h>

namespace Ecs
{
	MaterialManager::Instance EnsureMaterials(Core::ECS::Actor& p_actor)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene == nullptr)
		{
			return 0;
		}
		MaterialManager& materials = scene->GetMaterialRendererManager();
		const utils::Entity entity = p_actor.GetEntity();
		if (!materials.HasComponent(entity))
		{
			materials.Create(entity);
		}
		return materials.GetInstance(entity);
	}

	MaterialData* MaterialsOf(Core::ECS::Actor& p_actor)
	{
		Core::SceneSystem::Scene* scene = p_actor.GetScene();
		if (scene == nullptr)
		{
			return nullptr;
		}
		MaterialManager& materials = scene->GetMaterialRendererManager();
		const MaterialManager::Instance instance = materials.GetInstance(p_actor.GetEntity());
		return instance != 0 ? &materials.Get(instance) : nullptr;
	}

	void FillWithMaterial(Core::ECS::Actor& p_actor, ::Rendering::Data::MaterialInstance& p_material)
	{
		if (MaterialData* data = MaterialsOf(p_actor))
		{
			for (uint8_t i = 0; i < data->materials.size(); ++i)
			{
				data->materials[i] = &p_material;
			}
		}
	}

	void SetMaterialAtIndex(
		Core::ECS::Actor& p_actor,
		uint8_t p_index,
		::Rendering::Data::MaterialInstance& p_material)
	{
		if (MaterialData* data = MaterialsOf(p_actor))
		{
			data->materials[p_index] = &p_material;
		}
	}

	void SetMaterialInstanceAtIndex(
		Core::ECS::Actor& p_actor,
		uint8_t p_index,
		std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance)
	{
		MaterialData* data = MaterialsOf(p_actor);
		if (data == nullptr || p_index >= data->materials.size() || p_instance == nullptr)
		{
			return;
		}
		data->materials[p_index] = p_instance.get();
		data->ownedInstances.push_back(std::move(p_instance));
	}

	void FillWithMaterialInstance(
		Core::ECS::Actor& p_actor,
		std::unique_ptr<::Rendering::Data::MaterialInstance> p_instance)
	{
		MaterialData* data = MaterialsOf(p_actor);
		if (data == nullptr || p_instance == nullptr)
		{
			return;
		}
		::Rendering::Data::MaterialInstance* instance = p_instance.get();
		data->ownedInstances.push_back(std::move(p_instance));
		for (uint8_t i = 0; i < data->materials.size(); ++i)
		{
			data->materials[i] = instance;
		}
	}

	::Rendering::Data::MaterialInstance* MaterialAtIndex(Core::ECS::Actor& p_actor, uint8_t p_index)
	{
		MaterialData* data = MaterialsOf(p_actor);
		return data != nullptr ? data->materials.at(p_index) : nullptr;
	}

	void RemoveMaterialAtIndex(Core::ECS::Actor& p_actor, uint8_t p_index)
	{
		MaterialData* data = MaterialsOf(p_actor);
		if (data != nullptr && p_index < data->materials.size())
		{
			data->materials[p_index] = nullptr;
		}
	}

	void RemoveMaterialByInstance(
		Core::ECS::Actor& p_actor,
		::Rendering::Data::MaterialInstance& p_instance)
	{
		if (MaterialData* data = MaterialsOf(p_actor))
		{
			for (uint8_t i = 0; i < data->materials.size(); ++i)
			{
				if (data->materials[i] == &p_instance)
				{
					data->materials[i] = nullptr;
				}
			}
		}
	}

	void RemoveAllMaterials(Core::ECS::Actor& p_actor)
	{
		if (MaterialData* data = MaterialsOf(p_actor))
		{
			for (uint8_t i = 0; i < data->materials.size(); ++i)
			{
				data->materials[i] = nullptr;
			}
		}
	}

	void SetVisibilityFlags(Core::ECS::Actor& p_actor, ::Core::Rendering::EVisibilityFlags p_flags)
	{
		if (MaterialData* data = MaterialsOf(p_actor))
		{
			data->visibilityFlags = p_flags;
		}
	}

	::Core::Rendering::EVisibilityFlags VisibilityFlags(Core::ECS::Actor& p_actor)
	{
		MaterialData* data = MaterialsOf(p_actor);
		return data != nullptr ? data->visibilityFlags : ::Core::Rendering::EVisibilityFlags::ALL;
	}

	bool HasVisibilityFlags(Core::ECS::Actor& p_actor, ::Core::Rendering::EVisibilityFlags p_flags)
	{
		return ::Core::Rendering::SatisfiesVisibility(VisibilityFlags(p_actor), p_flags);
	}

	void SetUserMatrixElement(
		Core::ECS::Actor& p_actor,
		uint32_t p_row,
		uint32_t p_column,
		float p_value)
	{
		MaterialData* data = MaterialsOf(p_actor);
		if (data != nullptr && p_row < 4 && p_column < 4)
		{
			data->userMatrix.data[4 * p_row + p_column] = p_value;
		}
	}

	float UserMatrixElement(Core::ECS::Actor& p_actor, uint32_t p_row, uint32_t p_column)
	{
		MaterialData* data = MaterialsOf(p_actor);
		if (data != nullptr && p_row < 4 && p_column < 4)
		{
			return data->userMatrix.data[4 * p_row + p_column];
		}
		return 0.0f;
	}
}
