#pragma once

// RenderableManager: the storage of the model renderer component, ported from filament's
// FRenderableManager shape (the model pointer / bounds / frustum behaviour columns of the
// renderable SoA). Same layout as TransformManager: one row per Entity, columns packed in a
// single allocation, Entity -> Instance is one hash lookup.

#include <utils/Entity.h>
#include <utils/SingleInstanceComponentManager.h>
#include <utils/Slice.h>

#include "Rendering/Geometry/BoundingSphere.h"

#include <cstddef>
#include <cstdint>

namespace Rendering::Resources { class Model; }

namespace Ecs
{
	class RenderableManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		/// Kept in sync with the historical CModelRenderer::EFrustumBehaviour values (they are
		/// written to the scene files).
		enum class EFrustumBehaviour
		{
			DISABLED = 0,
			DEPRECATED_MODEL_BOUNDS = 1,
			MESH_BOUNDS = 2,
			CUSTOM_BOUNDS = 3
		};

		RenderableManager() noexcept;
		~RenderableManager() noexcept;

		RenderableManager(RenderableManager const&) = delete;
		RenderableManager& operator=(RenderableManager const&) = delete;

		void Create(utils::Entity e);
		void Destroy(utils::Entity e) noexcept;

		/// Drops the rows of entities that are no longer alive in the EntityManager.
		void Gc(utils::EntityManager& p_entityManager) noexcept;

		bool HasComponent(utils::Entity e) const noexcept;
		Instance GetInstance(utils::Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		utils::Entity GetEntity(Instance i) const noexcept;
		utils::Entity const* GetEntities() const noexcept;

		void SetModel(Instance i, ::Rendering::Resources::Model* model);
		::Rendering::Resources::Model* GetModel(Instance i) const noexcept;

		void SetFrustumBehaviour(Instance i, EFrustumBehaviour behaviour) noexcept;
		EFrustumBehaviour GetFrustumBehaviour(Instance i) const noexcept;

		::Rendering::Geometry::BoundingSphere const& GetCustomBoundingSphere(Instance i) const noexcept;
		void SetCustomBoundingSphere(Instance i, ::Rendering::Geometry::BoundingSphere const& sphere) noexcept;

		/// The column the culling / draw pass iterates.
		utils::Slice<::Rendering::Resources::Model* const> GetModels() const noexcept;

	private:
		enum
		{
			MODEL,
			CUSTOM_BOUNDING_SPHERE,
			FRUSTUM_BEHAVIOUR
		};

		using Base = utils::SingleInstanceComponentManager<
				::Rendering::Resources::Model*,          // MODEL
				::Rendering::Geometry::BoundingSphere,   // CUSTOM_BOUNDING_SPHERE
				EFrustumBehaviour                      // FRUSTUM_BEHAVIOUR
		>;

		struct Sim : public Base
		{
			using Base::gc;

			typename Base::SoA& GetSoA() { return mData; }
			typename Base::SoA const& GetSoA() const { return mData; }

			struct Proxy
			{
				UTILS_ALWAYS_INLINE
				Proxy(Base& sim, Instance i) noexcept : model{ sim, i } {}

				union
				{
					Field<MODEL>                 model;
					Field<CUSTOM_BOUNDING_SPHERE> customBoundingSphere;
					Field<FRUSTUM_BEHAVIOUR>     frustumBehaviour;
				};
			};

			UTILS_ALWAYS_INLINE Proxy operator[](Instance i) noexcept { return { *this, i }; }
			UTILS_ALWAYS_INLINE Proxy operator[](Instance i) const noexcept { return { const_cast<Sim&>(*this), i }; }
		};

		template<size_t E>
		decltype(auto) At(Instance i) noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		template<size_t E>
		decltype(auto) At(Instance i) const noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		Sim mManager;
	};
}
