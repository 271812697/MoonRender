#include "Ecs/TransformManager.h"

#include "Maths/FMatrix3.h"

#include <utils/debug.h>

#include <cassert>
#include <utility>

namespace Ecs
{
	namespace
	{
		// local = T(position) * R(rotation) * S(scale) -- same formula as
		// Maths::FTransform::GenerateMatricesLocal.
		Maths::FMatrix4 ComposeTransform(Maths::FVector3 const& position,
				Maths::FQuaternion const& rotation, Maths::FVector3 const& scale)
		{
			return Maths::FMatrix4::Translation(position)
					* Maths::FQuaternion::ToMatrix4(Maths::FQuaternion::Normalize(rotation))
					* Maths::FMatrix4::Scaling(scale);
		}

		// Same decomposition as Maths::FTransform::PreDecomposeWorldMatrix.
		void DecomposeMatrix(Maths::FMatrix4 const& matrix, Maths::FVector3& position,
				Maths::FQuaternion& rotation, Maths::FVector3& scale)
		{
			position.x = matrix(0, 3);
			position.y = matrix(1, 3);
			position.z = matrix(2, 3);

			Maths::FVector3 columns[3] =
			{
				{ matrix(0, 0), matrix(1, 0), matrix(2, 0) },
				{ matrix(0, 1), matrix(1, 1), matrix(2, 1) },
				{ matrix(0, 2), matrix(1, 2), matrix(2, 2) },
			};

			scale.x = Maths::FVector3::Length(columns[0]);
			scale.y = Maths::FVector3::Length(columns[1]);
			scale.z = Maths::FVector3::Length(columns[2]);

			if (scale.x) { columns[0] /= scale.x; }
			if (scale.y) { columns[1] /= scale.y; }
			if (scale.z) { columns[2] /= scale.z; }

			Maths::FMatrix3 const rotationMatrix(
					columns[0].x, columns[1].x, columns[2].x,
					columns[0].y, columns[1].y, columns[2].y,
					columns[0].z, columns[1].z, columns[2].z);

			rotation = Maths::FQuaternion(rotationMatrix);
		}
	}

	// ---------------------------------------------------------------------------------------------
	// lifetime
	// ---------------------------------------------------------------------------------------------

	TransformManager::TransformManager() noexcept
	{
		// Row 0 is the reserved dummy row of SingleInstanceComponentManager. Root nodes compute
		// `world = worldOf(parent) * local` with parent == 0, so row 0 must be the identity.
		At<LOCAL_SCALE>(0) = Maths::FVector3::One;
		At<WORLD_SCALE>(0) = Maths::FVector3::One;
		At<LOCAL_ROTATION>(0) = Maths::FQuaternion::Identity;
		At<WORLD_ROTATION>(0) = Maths::FQuaternion::Identity;
		At<LOCAL_MATRIX>(0) = Maths::FMatrix4::Identity;
		At<WORLD_MATRIX>(0) = Maths::FMatrix4::Identity;
	}

	TransformManager::~TransformManager() noexcept = default;

	void TransformManager::InitializeRow(Instance i) noexcept
	{
		At<LOCAL_POSITION>(i) = Maths::FVector3::Zero;
		At<LOCAL_ROTATION>(i) = Maths::FQuaternion::Identity;
		At<LOCAL_SCALE>(i) = Maths::FVector3::One;
		At<LOCAL_MATRIX>(i) = Maths::FMatrix4::Identity;
		At<WORLD_MATRIX>(i) = Maths::FMatrix4::Identity;
		At<WORLD_POSITION>(i) = Maths::FVector3::Zero;
		At<WORLD_ROTATION>(i) = Maths::FQuaternion::Identity;
		At<WORLD_SCALE>(i) = Maths::FVector3::One;
	}

	void TransformManager::Create(utils::Entity e)
	{
		Create(e, 0);
	}

	void TransformManager::Create(utils::Entity e, Instance parent)
	{
		if (UTILS_UNLIKELY(mManager.hasComponent(e)))
		{
			Destroy(e);
		}

		// always appended at the end: existing instances stay valid
		Instance const i = mManager.addComponent(e);
		if (i && i != parent)
		{
			At<PARENT>(i) = 0;
			At<FIRST_CHILD>(i) = 0;
			At<NEXT>(i) = 0;
			At<PREV>(i) = 0;
			InitializeRow(i);
			InsertNode(i, parent);
			UpdateNodeTransform(i);
		}
	}

	void TransformManager::Destroy(utils::Entity e) noexcept
	{
		Instance const i = mManager.getInstance(e);
		ValidateNode(i);
		if (i)
		{
			// 1) unlink from the hierarchy
			RemoveNode(i);

			// our children become root nodes, but they keep their world transform:
			// their local transform is rebased on the world they had (same rule as
			// Maths::FTransform::NotificationHandler on TRANSFORM_DESTROYED)
			Instance child = At<FIRST_CHILD>(i);
			while (child)
			{
				Instance const next = At<NEXT>(child);

				At<LOCAL_MATRIX>(child) = At<WORLD_MATRIX>(child);
				DecomposeMatrix(At<LOCAL_MATRIX>(child),
						At<LOCAL_POSITION>(child),
						At<LOCAL_ROTATION>(child),
						At<LOCAL_SCALE>(child));

				At<PARENT>(child) = 0;
				At<PREV>(child) = 0;
				At<NEXT>(child) = 0;

				child = next;
			}
			At<FIRST_CHILD>(i) = 0;

			// 2) remove the row (swap-with-last)
			Instance const moved = mManager.removeComponent(e);

			// 3) the row that used to be last now lives at i: repair the links pointing at it
			if (moved != i)
			{
				FixNodeLinks(i);
			}
		}
	}

	bool TransformManager::HasComponent(utils::Entity e) const noexcept
	{
		return mManager.hasComponent(e);
	}

	TransformManager::Instance TransformManager::GetInstance(utils::Entity e) const noexcept
	{
		return mManager.getInstance(e);
	}

	size_t TransformManager::GetComponentCount() const noexcept
	{
		return mManager.getComponentCount();
	}

	utils::Entity TransformManager::GetEntity(Instance i) const noexcept
	{
		return mManager.getEntity(i);
	}

	utils::Entity const* TransformManager::GetEntities() const noexcept
	{
		return mManager.getEntities();
	}

	// ---------------------------------------------------------------------------------------------
	// hierarchy
	// ---------------------------------------------------------------------------------------------

	void TransformManager::SetParent(Instance i, Instance newParent) noexcept
	{
		// An instance that is not in the manager any more (a row that was destroyed while the caller
		// still held the handle, e.g. during a scene teardown) has no node to set: it is ignored
		// rather than read out of range. ValidateNode only ever saw this in a debug build.
		if (i == 0 || i > mManager.getComponentCount())
		{
			return;
		}
		ValidateNode(i);
		if (!i)
		{
			return;
		}
		Instance const oldParent = At<PARENT>(i);
		if (oldParent == newParent)
		{
			return;
		}

		// reject cycles: the new parent must not be one of our descendants
		for (Instance p = newParent; p; p = At<PARENT>(p))
		{
			if (p == i)
			{
				// refuse to create a cycle: that would make UpdateNodeTransform() recurse forever
				return;
			}
		}

		RemoveNode(i);
		InsertNode(i, newParent);
		UpdateNodeTransform(i);
		// Note: the child is not reordered after its parent in the array here; that is fine
		// because the world matrix of a node is computed from its parent's current value.
		// CommitLocalTransformTransaction() does reorder everything as an optimization.
	}

	TransformManager::Instance TransformManager::GetParent(Instance i) const noexcept
	{
		return i ? At<PARENT>(i) : 0;
	}

	TransformManager::Instance TransformManager::GetFirstChild(Instance i) const noexcept
	{
		return i ? At<FIRST_CHILD>(i) : 0;
	}

	TransformManager::Instance TransformManager::GetNextSibling(Instance i) const noexcept
	{
		return i ? At<NEXT>(i) : 0;
	}

	size_t TransformManager::GetChildCount(Instance i) const noexcept
	{
		size_t count = 0;
		for (Instance child = i ? At<FIRST_CHILD>(i) : 0; child;
				child = At<NEXT>(child))
		{
			++count;
		}
		return count;
	}

	size_t TransformManager::GetChildren(Instance i, utils::Entity* children, size_t count) const noexcept
	{
		Instance child = i ? At<FIRST_CHILD>(i) : 0;
		size_t written = 0;
		while (child && written < count)
		{
			children[written++] = mManager.getEntity(child);
			child = At<NEXT>(child);
		}
		return written;
	}

	void TransformManager::InsertNode(Instance i, Instance parent) noexcept
	{
		assert_invariant(At<PARENT>(i) == 0);

		At<PARENT>(i) = parent;
		At<PREV>(i) = 0;
		At<NEXT>(i) = 0;
		if (parent)
		{
			// insert ourselves first in the parent's children list
			Instance const next = At<FIRST_CHILD>(parent);
			At<NEXT>(i) = next;
			At<FIRST_CHILD>(parent) = i;
			if (next)
			{
				At<PREV>(next) = i;
			}
		}
		ValidateNode(i);
		ValidateNode(parent);
	}

	void TransformManager::RemoveNode(Instance i) noexcept
	{
		Instance const parent = At<PARENT>(i);
		Instance const prev = At<PREV>(i);
		Instance const next = At<NEXT>(i);
		if (prev)
		{
			At<NEXT>(prev) = next;
		}
		else if (parent)
		{
			// no previous sibling: we are the parent's first child
			At<FIRST_CHILD>(parent) = next;
		}
		if (next)
		{
			At<PREV>(next) = prev;
		}
#ifndef NDEBUG
		At<PARENT>(i) = 0;
		At<PREV>(i) = 0;
		At<NEXT>(i) = 0;
#endif
	}

	void TransformManager::FixNodeLinks(Instance i) noexcept
	{
		Instance const parent = At<PARENT>(i);
		Instance const prev = At<PREV>(i);
		Instance const next = At<NEXT>(i);
		if (prev)
		{
			At<NEXT>(prev) = i;
		}
		else if (parent)
		{
			At<FIRST_CHILD>(parent) = i;
		}
		if (next)
		{
			At<PREV>(next) = i;
		}
		// re-parent our children to us
		Instance child = At<FIRST_CHILD>(i);
		while (child)
		{
			assert_invariant(child != i);
			At<PARENT>(child) = i;
			child = At<NEXT>(child);
		}
		ValidateNode(i);
	}

	void TransformManager::SwapNode(Instance i, Instance j) noexcept
	{
		ValidateNode(i);
		ValidateNode(j);

		// swap the data columns
		std::swap(At<LOCAL_POSITION>(i), At<LOCAL_POSITION>(j));
		std::swap(At<LOCAL_ROTATION>(i), At<LOCAL_ROTATION>(j));
		std::swap(At<LOCAL_SCALE>(i), At<LOCAL_SCALE>(j));
		std::swap(At<LOCAL_MATRIX>(i), At<LOCAL_MATRIX>(j));
		std::swap(At<WORLD_MATRIX>(i), At<WORLD_MATRIX>(j));
		std::swap(At<WORLD_POSITION>(i), At<WORLD_POSITION>(j));
		std::swap(At<WORLD_ROTATION>(i), At<WORLD_ROTATION>(j));
		std::swap(At<WORLD_SCALE>(i), At<WORLD_SCALE>(j));

		// this swaps the Entity column and the entity -> instance map: each entity keeps its data
		mManager.swap(i, j);

		// The link columns hold *slot* references, so they need a third row to be swapped
		// without overwriting one side. Row end() is guaranteed to be allocated by
		// ComputeAllWorldTransforms().
		assert_invariant(mManager.GetSoA().capacity() >= mManager.GetSoA().size() + 1);
		Instance const t = mManager.end();

		At<PARENT>(t) = At<PARENT>(i);
		At<FIRST_CHILD>(t) = At<FIRST_CHILD>(i);
		At<NEXT>(t) = At<NEXT>(i);
		At<PREV>(t) = At<PREV>(i);
		FixNodeLinks(t);

		At<PARENT>(i) = At<PARENT>(j);
		At<FIRST_CHILD>(i) = At<FIRST_CHILD>(j);
		At<NEXT>(i) = At<NEXT>(j);
		At<PREV>(i) = At<PREV>(j);
		FixNodeLinks(i);

		At<PARENT>(j) = At<PARENT>(t);
		At<FIRST_CHILD>(j) = At<FIRST_CHILD>(t);
		At<NEXT>(j) = At<NEXT>(t);
		At<PREV>(j) = At<PREV>(t);
		FixNodeLinks(j);
	}

	// ---------------------------------------------------------------------------------------------
	// local transform
	// ---------------------------------------------------------------------------------------------

	void TransformManager::SetLocalTransform(Instance i, Maths::FMatrix4 const& local) noexcept
	{
		ValidateNode(i);
		if (!i)
		{
			return;
		}
		At<LOCAL_MATRIX>(i) = local;
		// keep the TRS columns consistent with the matrix (the old Maths::FTransform left them
		// stale here, which made GetLocalPosition() lie after a SetMatrix()).
		DecomposeMatrix(local,
				At<LOCAL_POSITION>(i),
				At<LOCAL_ROTATION>(i),
				At<LOCAL_SCALE>(i));

		if (UTILS_LIKELY(!mLocalTransformTransactionOpen))
		{
			UpdateNodeTransform(i);
		}
	}

	void TransformManager::SetLocalPosition(Instance i, Maths::FVector3 const& position) noexcept
	{
		ValidateNode(i);
		if (!i)
		{
			return;
		}
		At<LOCAL_POSITION>(i) = position;
		At<LOCAL_MATRIX>(i) = ComposeTransform(position,
				At<LOCAL_ROTATION>(i),
				At<LOCAL_SCALE>(i));

		if (UTILS_LIKELY(!mLocalTransformTransactionOpen))
		{
			UpdateNodeTransform(i);
		}
	}

	void TransformManager::SetLocalRotation(Instance i, Maths::FQuaternion const& rotation) noexcept
	{
		ValidateNode(i);
		if (!i)
		{
			return;
		}
		At<LOCAL_ROTATION>(i) = rotation;
		At<LOCAL_MATRIX>(i) = ComposeTransform(
				At<LOCAL_POSITION>(i), rotation,
				At<LOCAL_SCALE>(i));

		if (UTILS_LIKELY(!mLocalTransformTransactionOpen))
		{
			UpdateNodeTransform(i);
		}
	}

	void TransformManager::SetLocalScale(Instance i, Maths::FVector3 const& scale) noexcept
	{
		ValidateNode(i);
		if (!i)
		{
			return;
		}
		At<LOCAL_SCALE>(i) = scale;
		At<LOCAL_MATRIX>(i) = ComposeTransform(
				At<LOCAL_POSITION>(i),
				At<LOCAL_ROTATION>(i), scale);

		if (UTILS_LIKELY(!mLocalTransformTransactionOpen))
		{
			UpdateNodeTransform(i);
		}
	}

	void TransformManager::TranslateLocal(Instance i, Maths::FVector3 const& translation) noexcept
	{
		SetLocalPosition(i, GetLocalPosition(i) + translation);
	}

	void TransformManager::RotateLocal(Instance i, Maths::FQuaternion const& rotation) noexcept
	{
		SetLocalRotation(i, GetLocalRotation(i) * rotation);
	}

	void TransformManager::ScaleLocal(Instance i, Maths::FVector3 const& scale) noexcept
	{
		SetLocalScale(i, GetLocalScale(i) * scale);
	}

	Maths::FVector3 const& TransformManager::GetLocalPosition(Instance i) const noexcept
	{
		return At<LOCAL_POSITION>(i);
	}

	Maths::FQuaternion const& TransformManager::GetLocalRotation(Instance i) const noexcept
	{
		return At<LOCAL_ROTATION>(i);
	}

	Maths::FVector3 const& TransformManager::GetLocalScale(Instance i) const noexcept
	{
		return At<LOCAL_SCALE>(i);
	}

	Maths::FMatrix4 const& TransformManager::GetLocalMatrix(Instance i) const noexcept
	{
		return At<LOCAL_MATRIX>(i);
	}

	// ---------------------------------------------------------------------------------------------
	// world transform
	// ---------------------------------------------------------------------------------------------

	void TransformManager::SetWorldTransform(Instance i, Maths::FMatrix4 const& world) noexcept
	{
		ValidateNode(i);
		if (!i)
		{
			return;
		}
		At<WORLD_MATRIX>(i) = world;
		DecomposeMatrix(world,
				At<WORLD_POSITION>(i),
				At<WORLD_ROTATION>(i),
				At<WORLD_SCALE>(i));

		UpdateLocalFromWorld(i);

		if (UTILS_LIKELY(!mLocalTransformTransactionOpen))
		{
			// our own world matrix is already correct; only the subtree must follow
			Instance const child = At<FIRST_CHILD>(i);
			if (UTILS_UNLIKELY(child))
			{
				TransformChildren(child);
			}
		}
	}

	void TransformManager::SetWorldPosition(Instance i, Maths::FVector3 const& position) noexcept
	{
		if (!i)
		{
			return;
		}
		SetWorldTransform(i, ComposeTransform(position,
				At<WORLD_ROTATION>(i),
				At<WORLD_SCALE>(i)));
	}

	void TransformManager::SetWorldRotation(Instance i, Maths::FQuaternion const& rotation) noexcept
	{
		if (!i)
		{
			return;
		}
		SetWorldTransform(i, ComposeTransform(
				At<WORLD_POSITION>(i), rotation,
				At<WORLD_SCALE>(i)));
	}

	void TransformManager::SetWorldScale(Instance i, Maths::FVector3 const& scale) noexcept
	{
		if (!i)
		{
			return;
		}
		SetWorldTransform(i, ComposeTransform(
				At<WORLD_POSITION>(i),
				At<WORLD_ROTATION>(i), scale));
	}

	Maths::FVector3 const& TransformManager::GetWorldPosition(Instance i) const noexcept
	{
		return At<WORLD_POSITION>(i);
	}

	Maths::FQuaternion const& TransformManager::GetWorldRotation(Instance i) const noexcept
	{
		return At<WORLD_ROTATION>(i);
	}

	Maths::FVector3 const& TransformManager::GetWorldScale(Instance i) const noexcept
	{
		return At<WORLD_SCALE>(i);
	}

	Maths::FMatrix4 const& TransformManager::GetWorldMatrix(Instance i) const noexcept
	{
		return At<WORLD_MATRIX>(i);
	}

	Maths::FVector3 TransformManager::GetWorldForward(Instance i) const noexcept
	{
		return GetWorldRotation(i) * Maths::FVector3::Forward;
	}

	Maths::FVector3 TransformManager::GetWorldUp(Instance i) const noexcept
	{
		return GetWorldRotation(i) * Maths::FVector3::Up;
	}

	Maths::FVector3 TransformManager::GetWorldRight(Instance i) const noexcept
	{
		return GetWorldRotation(i) * Maths::FVector3::Right;
	}

	Maths::FVector3 TransformManager::GetLocalForward(Instance i) const noexcept
	{
		return GetLocalRotation(i) * Maths::FVector3::Forward;
	}

	Maths::FVector3 TransformManager::GetLocalUp(Instance i) const noexcept
	{
		return GetLocalRotation(i) * Maths::FVector3::Up;
	}

	Maths::FVector3 TransformManager::GetLocalRight(Instance i) const noexcept
	{
		return GetLocalRotation(i) * Maths::FVector3::Right;
	}

	utils::Slice<const Maths::FMatrix4> TransformManager::GetWorldMatrices() const noexcept
	{
		return mManager.slice<WORLD_MATRIX>();
	}

	// ---------------------------------------------------------------------------------------------
	// batching / gc
	// ---------------------------------------------------------------------------------------------

	void TransformManager::OpenLocalTransformTransaction() noexcept
	{
		mLocalTransformTransactionOpen = true;
	}

	void TransformManager::CommitLocalTransformTransaction() noexcept
	{
		if (mLocalTransformTransactionOpen)
		{
			mLocalTransformTransactionOpen = false;
			ComputeAllWorldTransforms();
		}
	}

	void TransformManager::Gc(utils::EntityManager& em) noexcept
	{
		mManager.gc(em, [this](utils::Entity e)
		{
			Destroy(e);
		});
	}

	// ---------------------------------------------------------------------------------------------
	// internals
	// ---------------------------------------------------------------------------------------------

	void TransformManager::UpdateNodeTransform(Instance i) noexcept
	{
		if (UTILS_UNLIKELY(mLocalTransformTransactionOpen))
		{
			return;
		}
		ValidateNode(i);
		if (!i)
		{
			return;
		}

		// row 0 is the identity, so a root node needs no special case
		Instance const parent = At<PARENT>(i);
		At<WORLD_MATRIX>(i) =
				At<WORLD_MATRIX>(parent) * At<LOCAL_MATRIX>(i);

		DecomposeMatrix(At<WORLD_MATRIX>(i),
				At<WORLD_POSITION>(i),
				At<WORLD_ROTATION>(i),
				At<WORLD_SCALE>(i));

		Instance const child = At<FIRST_CHILD>(i);
		if (UTILS_UNLIKELY(child))
		{
			TransformChildren(child);
		}
	}

	void TransformManager::TransformChildren(Instance child) noexcept
	{
		while (child)
		{
			Instance const parent = At<PARENT>(child);
			At<WORLD_MATRIX>(child) =
					At<WORLD_MATRIX>(parent) * At<LOCAL_MATRIX>(child);

			DecomposeMatrix(At<WORLD_MATRIX>(child),
					At<WORLD_POSITION>(child),
					At<WORLD_ROTATION>(child),
					At<WORLD_SCALE>(child));

			Instance const grandChild = At<FIRST_CHILD>(child);
			if (UTILS_UNLIKELY(grandChild))
			{
				TransformChildren(grandChild);
			}

			child = At<NEXT>(child);
		}
	}

	void TransformManager::UpdateLocalFromWorld(Instance i) noexcept
	{
		Instance const parent = At<PARENT>(i);
		Maths::FMatrix4 const local = parent
				? Maths::FMatrix4::Inverse(At<WORLD_MATRIX>(parent))
						* At<WORLD_MATRIX>(i)
				: At<WORLD_MATRIX>(i);

		At<LOCAL_MATRIX>(i) = local;
		DecomposeMatrix(local,
				At<LOCAL_POSITION>(i),
				At<LOCAL_ROTATION>(i),
				At<LOCAL_SCALE>(i));
	}

	void TransformManager::ComputeAllWorldTransforms() noexcept
	{
		// SwapNode() needs one extra row as scratch space
		auto& soa = mManager.GetSoA();
		soa.ensureCapacity(soa.size() + 1);

		for (Instance i = mManager.begin(), e = mManager.end(); i != e; ++i)
		{
			// make sure children always come after their parent
			while (UTILS_UNLIKELY(Instance(mManager[i].parent) > i))
			{
				SwapNode(i, mManager[i].parent);
			}

			Instance const parent = mManager[i].parent;
			assert_invariant(parent < i);

			At<WORLD_MATRIX>(i) =
					At<WORLD_MATRIX>(parent) * At<LOCAL_MATRIX>(i);

			DecomposeMatrix(At<WORLD_MATRIX>(i),
					At<WORLD_POSITION>(i),
					At<WORLD_ROTATION>(i),
					At<WORLD_SCALE>(i));
		}
	}

	void TransformManager::ValidateNode(UTILS_UNUSED_IN_RELEASE Instance i) const noexcept
	{
#ifndef NDEBUG
		if (!i)
		{
			return;
		}
		assert(i <= mManager.getComponentCount());

		Instance const parent = At<PARENT>(i);
		assert(parent <= mManager.getComponentCount());
		assert(parent != i);

		Instance const prev = At<PREV>(i);
		Instance const next = At<NEXT>(i);
		assert(!prev || prev <= mManager.getComponentCount());
		assert(!next || next <= mManager.getComponentCount());
		assert(!prev || At<NEXT>(prev) == i);
		assert(!next || At<PREV>(next) == i);
		assert(!prev || At<PARENT>(prev) == parent);
		assert(!next || At<PARENT>(next) == parent);

		for (Instance child = At<FIRST_CHILD>(i); child;
				child = At<NEXT>(child))
		{
			assert(child <= mManager.getComponentCount());
			assert(child != i);
			assert(At<PARENT>(child) == i);
		}
#endif
	}
}
