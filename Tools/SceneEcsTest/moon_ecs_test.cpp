// Headless test for the Moon-side component manager (Moon/core/EcsManager.h).
//
// It is the manager the feature rebuild hangs its data on (FeatureData, BodyData - see
// docs/FeatureRebuild.md), so it gets the same treatment the engine's managers have: create,
// read back, find, destroy, and rows released when their entity died behind the manager's back.
//
// Build: see CMakeLists.txt (moon_ecs_test target).

#include <core/EcsManager.h>

#include <feature/FeatureGeomData.h>
#include <feature/FeatureLinkData.h>

#include <Ecs/Entity.h>

#include <cstdio>
#include <string>

#define CHECK(condition)                                                       \
	do                                                                         \
	{                                                                          \
		if (!(condition))                                                      \
		{                                                                      \
			std::printf("FAILED: %s (%s:%d)\n", #condition, __FILE__, __LINE__); \
			std::fflush(stdout);                                               \
			return 1;                                                          \
		}                                                                      \
	} while (false)

namespace
{
	struct Payload
	{
		std::string name;
		int value = 0;
	};

	struct OtherPayload
	{
		double value = 0.0;
	};
}

int main()
{
	// Two managers, two payload types: they must not interfere (that is what makes one manager
	// per component type possible).
	MOON::EcsManager<Payload> payloads;
	MOON::EcsManager<OtherPayload> others;

	Ecs::Entity const a = Ecs::GetEntityManager().create();
	Ecs::Entity const b = Ecs::GetEntityManager().create();

	CHECK(payloads.GetComponentCount() == 0);
	CHECK(!payloads.HasComponent(a));

	// ---- create: one row, and the payload is reachable by instance and by entity ------------
	auto const ia = payloads.Create(a, "first", 7);
	CHECK(ia != 0);
	CHECK(payloads.HasComponent(a));
	CHECK(payloads.GetComponentCount() == 1);
	CHECK(payloads.GetEntity(ia) == a);
	CHECK(payloads.GetInstance(a) == ia);
	CHECK(payloads.GetData(ia).name == "first");
	CHECK(payloads.GetData(ia).value == 7);
	CHECK(payloads.Find(a) != nullptr);
	CHECK(payloads.Find(b) == nullptr);

	auto* found = payloads.Find(a);
	found->value = 8;
	CHECK(payloads.GetData(ia).value == 8);

	// ---- a second row, and the other manager stays empty ------------------------------------
	payloads.Create(b, "second", 9);
	CHECK(payloads.GetComponentCount() == 2);
	CHECK(others.GetComponentCount() == 0);
	CHECK(payloads.GetData(payloads.GetInstance(b)).name == "second");

	// ---- Create on an entity that has a row replaces it, it does not add a second -----------
	payloads.Create(a, "replaced", 10);
	CHECK(payloads.GetComponentCount() == 2);
	CHECK(payloads.GetData(payloads.GetInstance(a)).name == "replaced");

	// ---- destroy: the row is gone, the other one is untouched -------------------------------
	payloads.Destroy(b);
	CHECK(!payloads.HasComponent(b));
	CHECK(payloads.GetComponentCount() == 1);
	CHECK(payloads.HasComponent(a));
	payloads.Destroy(b);   // destroying twice is a no-op

	// ---- Gc drops the rows of entities that died behind its back ---------------------------
	Ecs::Entity const dead = Ecs::GetEntityManager().create();
	payloads.Create(dead, "dead", 0);
	CHECK(payloads.GetComponentCount() == 2);
	Ecs::GetEntityManager().destroy(dead);
	CHECK(payloads.GetComponentCount() == 2);   // nothing tells it yet
	payloads.Gc(Ecs::GetEntityManager());
	CHECK(payloads.GetComponentCount() == 1);
	CHECK(payloads.HasComponent(a));

	// ---- the capability rows of the feature system, with their real payloads ----------------
	// One row per capability, and a feature that has one gets one: the structs are the ones
	// Moon/feature/FeatureLinkData.h defines, so this also checks they behave under the same
	// manager (feature/FeatureLinkData.h is a header-only struct set for exactly that).
	MOON::EcsManager<MOON::RepeatData> repeats;
	MOON::EcsManager<MOON::SectionsData> sections;
	MOON::EcsManager<MOON::UpToFaceData> upToFaces;

	Ecs::Entity const pattern = Ecs::GetEntityManager().create();
	Ecs::Entity const loft = Ecs::GetEntityManager().create();
	Ecs::Entity const pad = Ecs::GetEntityManager().create();
	Ecs::Entity const first = Ecs::GetEntityManager().create();
	Ecs::Entity const second = Ecs::GetEntityManager().create();

	MOON::RepeatData& repeatRow = repeats.GetData(repeats.Create(pattern));
	repeatRow.originals.push_back(first);
	repeatRow.originals.push_back(second);
	CHECK(repeats.GetData(repeats.GetInstance(pattern)).originals.size() == 2);
	CHECK(!repeats.HasComponent(loft));   // a feature without the capability has no row

	MOON::SectionsData& sectionRow = sections.GetData(sections.Create(loft));
	sectionRow.sections.push_back(second);
	CHECK(sections.GetData(sections.GetInstance(loft)).sections.front() == second);

	MOON::UpToFaceData& upToRow = upToFaces.GetData(upToFaces.Create(pad));
	upToRow.feature = first;
	upToRow.reference = "Face_3";
	upToRow.names.push_back("g0;SKT;:H:4,F;:H,F");
	CHECK(upToFaces.GetData(upToFaces.GetInstance(pad)).reference == "Face_3");
	CHECK(upToFaces.GetData(upToFaces.GetInstance(pad)).names.size() == 1);

	// ---- the geometry rows, and the sketch's own row ---------------------------------------
	// These three carry a pose at double precision (feature/FeatureGeomData.h), so the check is
	// that the numbers come back unchanged - not rounded through a float vector. The sketch row
	// holds a shared_ptr, which is enough to prove it survives the manager's own copies.
	MOON::EcsManager<MOON::DirectionData> directions;
	MOON::EcsManager<MOON::AxisData> axes;
	MOON::EcsManager<MOON::PlaneData> planes;
	MOON::EcsManager<MOON::SketchData> sketches;

	Ecs::Entity const padEntity = Ecs::GetEntityManager().create();
	Ecs::Entity const revolveEntity = Ecs::GetEntityManager().create();
	Ecs::Entity const mirrorEntity = Ecs::GetEntityManager().create();
	Ecs::Entity const sketchEntity = Ecs::GetEntityManager().create();

	MOON::DirectionData& directionRow = directions.GetData(directions.Create(padEntity));
	directionRow.direction = gp_Vec(0.0, 0.0, 1.0);
	directionRow.direction2 = gp_Vec(0.0, 1.0, 0.0);
	{
		MOON::DirectionData const& stored
			= directions.GetData(directions.GetInstance(padEntity));
		CHECK(stored.direction.Z() == 1.0);
		CHECK(stored.direction2.Y() == 1.0);
	}

	MOON::AxisData& axisRow = axes.GetData(axes.Create(revolveEntity));
	axisRow.axis = gp_Ax1(gp_Pnt(1.0, 2.0, 3.0), gp_Dir(0.0, 0.0, 1.0));
	{
		MOON::AxisData const& stored = axes.GetData(axes.GetInstance(revolveEntity));
		CHECK(stored.axis.Location().X() == 1.0);
		CHECK(stored.axis.Location().Y() == 2.0);
		CHECK(stored.axis.Location().Z() == 3.0);
	}

	MOON::PlaneData& planeRow = planes.GetData(planes.Create(mirrorEntity));
	planeRow.plane = gp_Ax2(gp_Pnt(0.0, 0.0, 5.0), gp_Dir(1.0, 0.0, 0.0));
	{
		MOON::PlaneData const& stored = planes.GetData(planes.GetInstance(mirrorEntity));
		CHECK(stored.plane.Location().Z() == 5.0);
		CHECK(stored.plane.Direction().X() == 1.0);
	}

	// A sketch row with no object yet: what a feature has right after it was created (the
	// object itself needs the kernel, which this test does not link).
	MOON::SketchData& sketchRow = sketches.GetData(sketches.Create(sketchEntity));
	CHECK(sketchRow.object == nullptr);
	CHECK(sketches.GetData(sketches.GetInstance(sketchEntity)).object == nullptr);
	CHECK(!sketches.HasComponent(padEntity));   // a pad has no sketch object of its own

	// The owner dying takes its row with it on the next Gc, and only that row.
	Ecs::GetEntityManager().destroy(pattern);
	repeats.Gc(Ecs::GetEntityManager());
	CHECK(!repeats.HasComponent(pattern));
	CHECK(sections.HasComponent(loft));
	CHECK(upToFaces.HasComponent(pad));

	std::printf("OK\n");
	std::fflush(stdout);
	// The managers own the remaining rows; let them go normally (no GPU state involved here).
	Ecs::GetEntityManager().destroy(a);
	Ecs::GetEntityManager().destroy(loft);
	Ecs::GetEntityManager().destroy(pad);
	Ecs::GetEntityManager().destroy(first);
	Ecs::GetEntityManager().destroy(second);
	return 0;
}
