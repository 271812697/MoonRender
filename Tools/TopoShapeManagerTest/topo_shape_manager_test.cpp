// Headless regression test for the ECS TopoShape ownership model.
//
// Uses real Part::TopoShape values (OCC vertices) but no renderer, scene or window.
// Run: Build\\bin\\Release\\TopoShapeManagerTest.exe

#include "core/component/TopoShapeManager.h"

#include <Ecs/Entity.h>

#include <BRepBuilderAPI_MakeVertex.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Pnt.hxx>

#include <cstdio>
#include <type_traits>

#define CHECK(condition)                                                        \
	do                                                                          \
	{                                                                           \
		if (!(condition))                                                       \
		{                                                                       \
			std::printf("FAILED: %s (%s:%d)\n", #condition, __FILE__, __LINE__); \
			std::fflush(stdout);                                                \
			return 1;                                                           \
		}                                                                       \
	} while (false)

namespace
{
	Part::TopoShape MakeVertex(double p_x)
	{
		return Part::TopoShape(BRepBuilderAPI_MakeVertex(gp_Pnt(p_x, 0.0, 0.0)).Vertex());
	}
}

int main()
{
	static_assert(!std::is_copy_constructible_v<MOON::CTopoShape>);
	static_assert(!std::is_move_constructible_v<MOON::CTopoShape>);

	utils::EntityManager& entities = Ecs::GetEntityManager();
	Ecs::Entity const a = entities.create();
	Ecs::Entity const b = entities.create();
	Ecs::Entity const missing = entities.create();

	MOON::TopoShapeManager shapes;
	CHECK(shapes.GetComponentCount() == 0);
	CHECK(shapes.Find(a) == nullptr);
	CHECK(!shapes.HasComponent(a));
	CHECK(!shapes.ReplaceShape(missing, MakeVertex(9.0)));
	CHECK(shapes.GetComponentCount() == 0);
	CHECK(shapes.Find(missing) == nullptr);

	// Attach creates one owned component; an initial empty shape is still a committed shape
	// state, so the revision advances from the fresh component's zero to one.
	MOON::CTopoShape* const emptyA = shapes.Attach(a);
	CHECK(emptyA != nullptr);
	CHECK(shapes.GetComponentCount() == 1);
	CHECK(shapes.Find(a) == emptyA);
	CHECK(shapes.HasComponent(a));
	CHECK(shapes.GetInstance(a) != 0);
	CHECK(shapes.GetEntity(shapes.GetInstance(a)) == a);
	CHECK(emptyA->GetRevision() == 1);
	CHECK(emptyA->GetTopoShape().isNull());

	// Attach on an existing row replaces the shape in place, does not add a row, and does not
	// invalidate the component pointer (the manager stores stable heap objects).
	MOON::CTopoShape* const replacedA = shapes.Attach(a);
	CHECK(replacedA == emptyA);
	CHECK(shapes.GetComponentCount() == 1);
	CHECK(replacedA->GetRevision() == 2);
	CHECK(replacedA->GetTopoShape().isNull());

	// Attach with a value commits the real OCC shape by value.
	Part::TopoShape const vertex1 = MakeVertex(1.0);
	CHECK(!vertex1.isNull());
	MOON::CTopoShape* const rowB = shapes.Attach(b, vertex1);
	CHECK(rowB != nullptr);
	CHECK(shapes.GetComponentCount() == 2);
	CHECK(rowB->GetRevision() == 1);
	CHECK(!rowB->GetTopoShape().isNull());
	CHECK(rowB->GetTopoShape().getShape().IsSame(vertex1.getShape()));

	// ReplaceShape is the only mutable-shape entry point: it replaces the value and bumps only
	// that row's revision.
	Part::TopoShape const vertex2 = MakeVertex(2.0);
	CHECK(shapes.ReplaceShape(b, vertex2));
	CHECK(rowB->GetRevision() == 2);
	CHECK(emptyA->GetRevision() == 2);
	CHECK(rowB->GetTopoShape().getShape().IsSame(vertex2.getShape()));
	CHECK(shapes.Find(b)->GetTopoShape().getShape().IsSame(vertex2.getShape()));
	CHECK(!shapes.ReplaceShape(missing, vertex2));
	CHECK(shapes.GetComponentCount() == 2);

	// Removing a row destroys only its component. Swap-with-last relocation of rows keeps the
	// component pointers (and their identity/revisions) intact.
	shapes.Remove(b);
	CHECK(shapes.GetComponentCount() == 1);
	CHECK(shapes.Find(b) == nullptr);
	CHECK(!shapes.HasComponent(b));
	CHECK(shapes.Find(a) == emptyA);
	CHECK(emptyA->GetRevision() == 2);
	shapes.Remove(b); // idempotent
	shapes.Remove(Ecs::Entity{});
	CHECK(shapes.GetComponentCount() == 1);

	// A row whose entity was destroyed behind the manager's back is released by Gc.
	Ecs::Entity const dead = entities.create();
	CHECK(shapes.Attach(dead, vertex1) != nullptr);
	CHECK(shapes.GetComponentCount() == 2);
	entities.destroy(dead);
	CHECK(shapes.HasComponent(dead));
	shapes.Gc(entities);
	CHECK(!shapes.HasComponent(dead));
	CHECK(shapes.GetComponentCount() == 1);
	CHECK(shapes.Find(a) == emptyA);
	CHECK(emptyA->GetRevision() == 2);

	entities.destroy(a);
	entities.destroy(b);
	entities.destroy(missing);
	std::printf("TopoShapeManagerTest: OK\n");
	std::fflush(stdout);
	return 0;
}
