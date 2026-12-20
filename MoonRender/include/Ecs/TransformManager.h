#pragma once

// TransformManager: the flagship of the new ECS storage. Ported from filament's
// FTransformManager (filament/src/components/TransformManager.cpp) onto the vendored
// utils::SingleInstanceComponentManager.
//
// Every Entity owns one *row* (an Instance) in the manager. A row is stored as one element
// of several parallel arrays ("columns"), so iterating all transforms reads contiguous memory.
// The hierarchy is stored in four more columns (parent/firstChild/next/prev) forming an
// intrusive linked list: re-parenting and unlinking are O(1) and never allocate.
//
//   Entity --(hash)--> Instance --(index)--> every column
//
// Behaviour matches the old Maths::FTransform:
//   local  = T(localPosition) * R(localRotation) * S(localScale)
//   world  = parentWorld * local
//   world TRS is decomposed from the world matrix.

#include <utils/Entity.h>
#include <utils/EntityManager.h>
#include <utils/SingleInstanceComponentManager.h>
#include <utils/Slice.h>

#include "Maths/FMatrix4.h"
#include "Maths/FQuaternion.h"
#include "Maths/FVector3.h"

#include <cstddef>
#include <cstdint>

namespace Ecs
{
	class TransformManager
	{
	public:
		using Instance = utils::EntityInstanceBase::Type;

		TransformManager() noexcept;
		~TransformManager() noexcept;

		TransformManager(TransformManager const&) = delete;
		TransformManager& operator=(TransformManager const&) = delete;

		// --- components -------------------------------------------------------------------

		/// Creates a transform for an entity (no-op when it already has one).
		void Create(utils::Entity e);

		/// Creates a transform for an entity, attached under an existing parent instance.
		void Create(utils::Entity e, Instance parent);

		/// Destroys the transform of an entity. Its children become root nodes.
		void Destroy(utils::Entity e) noexcept;

		bool HasComponent(utils::Entity e) const noexcept;
		Instance GetInstance(utils::Entity e) const noexcept;
		size_t GetComponentCount() const noexcept;
		utils::Entity GetEntity(Instance i) const noexcept;
		/// First entity of the internal array (index 0 is the reserved dummy row, skipped here).
		utils::Entity const* GetEntities() const noexcept;

		// --- hierarchy --------------------------------------------------------------------

		void SetParent(Instance i, Instance newParent) noexcept;
		Instance GetParent(Instance i) const noexcept;
		Instance GetFirstChild(Instance i) const noexcept;
		Instance GetNextSibling(Instance i) const noexcept;
		size_t GetChildCount(Instance i) const noexcept;
		size_t GetChildren(Instance i, utils::Entity* children, size_t count) const noexcept;

		// --- local transform --------------------------------------------------------------

		void SetLocalTransform(Instance i, Maths::FMatrix4 const& local) noexcept;
		void SetLocalPosition(Instance i, Maths::FVector3 const& position) noexcept;
		void SetLocalRotation(Instance i, Maths::FQuaternion const& rotation) noexcept;
		void SetLocalScale(Instance i, Maths::FVector3 const& scale) noexcept;

		void TranslateLocal(Instance i, Maths::FVector3 const& translation) noexcept;
		void RotateLocal(Instance i, Maths::FQuaternion const& rotation) noexcept;
		void ScaleLocal(Instance i, Maths::FVector3 const& scale) noexcept;

		Maths::FVector3 const& GetLocalPosition(Instance i) const noexcept;
		Maths::FQuaternion const& GetLocalRotation(Instance i) const noexcept;
		Maths::FVector3 const& GetLocalScale(Instance i) const noexcept;
		Maths::FMatrix4 const& GetLocalMatrix(Instance i) const noexcept;

		// --- world transform --------------------------------------------------------------

		/// Sets the world matrix and re-derives the local one from the parent.
		void SetWorldTransform(Instance i, Maths::FMatrix4 const& world) noexcept;
		void SetWorldPosition(Instance i, Maths::FVector3 const& position) noexcept;
		void SetWorldRotation(Instance i, Maths::FQuaternion const& rotation) noexcept;
		void SetWorldScale(Instance i, Maths::FVector3 const& scale) noexcept;

		Maths::FVector3 const& GetWorldPosition(Instance i) const noexcept;
		Maths::FQuaternion const& GetWorldRotation(Instance i) const noexcept;
		Maths::FVector3 const& GetWorldScale(Instance i) const noexcept;
		Maths::FMatrix4 const& GetWorldMatrix(Instance i) const noexcept;

		Maths::FVector3 GetWorldForward(Instance i) const noexcept;
		Maths::FVector3 GetWorldUp(Instance i) const noexcept;
		Maths::FVector3 GetWorldRight(Instance i) const noexcept;
		Maths::FVector3 GetLocalForward(Instance i) const noexcept;
		Maths::FVector3 GetLocalUp(Instance i) const noexcept;
		Maths::FVector3 GetLocalRight(Instance i) const noexcept;

		/// All world matrices, contiguous: this is the column the render/pick passes iterate.
		utils::Slice<const Maths::FMatrix4> GetWorldMatrices() const noexcept;

		// --- batching ---------------------------------------------------------------------

		/// While a transaction is open, local setters only touch the local columns:
		/// the world columns are recomputed once by CommitLocalTransformTransaction().
		void OpenLocalTransformTransaction() noexcept;
		void CommitLocalTransformTransaction() noexcept;

		/// Drops the transforms of entities that were destroyed in the EntityManager.
		void Gc(utils::EntityManager& em) noexcept;

	private:
		enum
		{
			LOCAL_POSITION,
			LOCAL_ROTATION,
			LOCAL_SCALE,
			LOCAL_MATRIX,
			WORLD_MATRIX,
			WORLD_POSITION,
			WORLD_ROTATION,
			WORLD_SCALE,
			PARENT,
			FIRST_CHILD,
			NEXT,
			PREV
		};

		using Base = utils::SingleInstanceComponentManager<
				Maths::FVector3,     // LOCAL_POSITION
				Maths::FQuaternion,  // LOCAL_ROTATION
				Maths::FVector3,     // LOCAL_SCALE
				Maths::FMatrix4,     // LOCAL_MATRIX
				Maths::FMatrix4,     // WORLD_MATRIX
				Maths::FVector3,     // WORLD_POSITION
				Maths::FQuaternion,  // WORLD_ROTATION
				Maths::FVector3,     // WORLD_SCALE
				Instance,            // PARENT
				Instance,            // FIRST_CHILD
				Instance,            // NEXT
				Instance             // PREV
		>;

		// Same trick as filament: a union of Field<> proxies gives `manager[i].world` syntax while
		// the data still lives in the SoA. All fields have the same layout (SoA& + Instance).
		struct Sim : public Base
		{
			using Base::gc;
			using Base::swap;

			typename Base::SoA& GetSoA() { return mData; }
			typename Base::SoA const& GetSoA() const { return mData; }

			struct Proxy
			{
				UTILS_ALWAYS_INLINE
				Proxy(Base& sim, Instance i) noexcept : local{ sim, i } {}

				union
				{
					Field<LOCAL_POSITION> localPosition;
					Field<LOCAL_ROTATION> localRotation;
					Field<LOCAL_SCALE>    localScale;
					Field<LOCAL_MATRIX>   local;
					Field<WORLD_MATRIX>   world;
					Field<WORLD_POSITION> worldPosition;
					Field<WORLD_ROTATION> worldRotation;
					Field<WORLD_SCALE>    worldScale;
					Field<PARENT>         parent;
					Field<FIRST_CHILD>    firstChild;
					Field<NEXT>           next;
					Field<PREV>           prev;
				};
			};

			UTILS_ALWAYS_INLINE Proxy operator[](Instance i) noexcept { return { *this, i }; }
			UTILS_ALWAYS_INLINE Proxy operator[](Instance i) const noexcept { return { const_cast<Sim&>(*this), i }; }
		};

		// --- internals --------------------------------------------------------------------

		// Direct column access. Unlike SingleInstanceComponentManager::elementAt(), this does not
		// assert on index 0: the dummy row is a legitimate operand (identity parent of root nodes).
		template<size_t E>
		decltype(auto) At(Instance i) noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		template<size_t E>
		decltype(auto) At(Instance i) const noexcept { return mManager.GetSoA().template elementAt<E>(i); }

		/// Recomputes the world matrix of i from its parent's, then walks its subtree.
		void UpdateNodeTransform(Instance i) noexcept;
		/// Re-derives the local matrix/TRS from the (already set) world matrix of i.
		void UpdateLocalFromWorld(Instance i) noexcept;
		void TransformChildren(Instance child) noexcept;

		void InsertNode(Instance i, Instance parent) noexcept;
		void RemoveNode(Instance i) noexcept;
		/// Repairs the links pointing at row i after that row has been moved in the array.
		void FixNodeLinks(Instance i) noexcept;
		void SwapNode(Instance i, Instance j) noexcept;

		void ComputeAllWorldTransforms() noexcept;

		void InitializeRow(Instance i) noexcept;
		void ValidateNode(Instance i) const noexcept;

		Sim mManager;
		bool mLocalTransformTransactionOpen = false;
	};
}
