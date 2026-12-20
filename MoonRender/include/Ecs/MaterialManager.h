#pragma once

// MaterialManager: the storage of the material renderer component.
//
// The payload is a MaterialData: the per-actor material instance list, the instances
// the component owns, the user matrix and the visibility flags. It is a heavy object (the
// material list alone is kMaxMaterialCount pointers), so the manager owns one per row and the
// row holds a pointer - the same shape as CameraManager.
//
// (The 255-entry std::string array that used to live next to it was write-only: it was filled
// from the model's material names and never read. It is gone.)

#include <utils/Entity.h>
#include <utils/SingleInstanceComponentManager.h>

#include "Core/Rendering/EVisibilityFlags.h"
#include "Maths/FMatrix4.h"
#include "Rendering/Data/MaterialInstance.h"

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

constexpr uint8_t kMaxMaterialCount = 0xFF;

namespace Ecs
{
	/** What a drawable draws with: an instance, not the material definition. */
	struct MaterialData
	{
		using MaterialList = std::array<::Rendering::Data::MaterialInstance*, kMaxMaterialCount>;

		MaterialList materials{};
		/** The instances created for this renderer (see SetMaterialInstanceAtIndex). */
		std::vector<std::unique_ptr<::Rendering::Data::MaterialInstance>> ownedInstances;
		Maths::FMatrix4 userMatrix;
		::Core::Rendering::EVisibilityFlags visibilityFlags = ::Core::Rendering::EVisibilityFlags::ALL;
	};

	class MaterialManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		MaterialManager() noexcept;
		~MaterialManager() noexcept;

		MaterialManager(MaterialManager const&) = delete;
		MaterialManager& operator=(MaterialManager const&) = delete;

		void Create(utils::Entity e);
		void Destroy(utils::Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(utils::Entity e) const noexcept;
		Instance GetInstance(utils::Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		utils::Entity GetEntity(Instance i) const noexcept;
		utils::Entity const* GetEntities() const noexcept;

		MaterialData& Get(Instance i) const noexcept;

	private:
		using Base = utils::SingleInstanceComponentManager<MaterialData*>;

		struct Sim : public Base
		{
			using Base::gc;
			typename Base::SoA& GetSoA() { return mData; }
			typename Base::SoA const& GetSoA() const { return mData; }
		};

		template<size_t E>
		decltype(auto) At(Instance i) noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		template<size_t E>
		decltype(auto) At(Instance i) const noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		Sim mManager;
	};
}
