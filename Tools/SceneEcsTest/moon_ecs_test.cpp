// Headless test for the Moon-side component managers:
//   - Moon/core/EcsManager.h (the generic manager template);
//   - Moon/feature/FeatureManager.h (the entity -> Feature* map the feature system hangs on).
//
// It gets the same treatment the engine's managers have: create, read back, find, replace,
// destroy, and rows released when their entity died behind the manager's back.
//
// Build: see CMakeLists.txt (moon_ecs_test target).

#include <core/EcsManager.h>

#include <feature/FeatureManager.h>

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

	// ---- FeatureManager: entity -> Feature* (non-owning, like the feature system's links) ---
	// The pointers are sentinels here on purpose: the manager stores and hands them back and
	// must never dereference or delete them.
	int fakeFeature = 0;
	int replacementFeature = 0;
	MOON::Feature* const featureA = reinterpret_cast<MOON::Feature*>(&fakeFeature);
	MOON::Feature* const featureB = reinterpret_cast<MOON::Feature*>(&replacementFeature);

	MOON::FeatureManager features;
	Ecs::Entity const featureEntity = Ecs::GetEntityManager().create();
	Ecs::Entity const otherFeatureEntity = Ecs::GetEntityManager().create();

	CHECK(features.GetComponentCount() == 0);
	CHECK(features.Find(featureEntity) == nullptr);

	features.Attach(featureEntity, featureA);
	CHECK(features.HasComponent(featureEntity));
	CHECK(features.GetComponentCount() == 1);
	CHECK(features.Find(featureEntity) == featureA);
	CHECK(features.FindEntity(featureA) == featureEntity);
	CHECK(features.FindEntity(featureB).isNull());
	CHECK(features.Get(features.GetInstance(featureEntity)) == featureA);
	CHECK(features.GetEntity(features.GetInstance(featureEntity)) == featureEntity);
	CHECK(features.GetEntities() != nullptr);

	features.Attach(otherFeatureEntity, featureB);
	CHECK(features.GetComponentCount() == 2);
	CHECK(features.FindEntity(featureB) == otherFeatureEntity);

	// Attaching to an entity that already has a feature replaces it; it does not add a row.
	features.Attach(featureEntity, featureB);
	CHECK(features.GetComponentCount() == 2);
	CHECK(features.Find(featureEntity) == featureB);
	CHECK(features.FindEntity(featureA).isNull());

	// Detaching drops only the map entry: the pointer itself is not touched.
	features.Detach(featureEntity);
	CHECK(!features.HasComponent(featureEntity));
	CHECK(features.GetComponentCount() == 1);
	CHECK(features.FindEntity(featureB) == otherFeatureEntity);
	features.Detach(featureEntity);   // detaching twice is a no-op

	// Gc drops the rows of entities that died behind the manager's back.
	Ecs::Entity const deadFeatureEntity = Ecs::GetEntityManager().create();
	features.Attach(deadFeatureEntity, featureA);
	CHECK(features.GetComponentCount() == 2);
	Ecs::GetEntityManager().destroy(deadFeatureEntity);
	CHECK(features.GetComponentCount() == 2);
	features.Gc(Ecs::GetEntityManager());
	CHECK(features.GetComponentCount() == 1);
	CHECK(features.Find(deadFeatureEntity) == nullptr);
	CHECK(features.FindEntity(featureA).isNull());
	CHECK(features.Find(otherFeatureEntity) == featureB);

	std::printf("OK\n");
	std::fflush(stdout);
	// The managers own the remaining rows; let them go normally (no GPU state involved here).
	Ecs::GetEntityManager().destroy(a);
	Ecs::GetEntityManager().destroy(featureEntity);
	Ecs::GetEntityManager().destroy(otherFeatureEntity);
	return 0;
}
