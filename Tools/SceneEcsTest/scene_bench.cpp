// Headless benchmark for the entity/scene storage.
//
// Same constraints as scene_test: links the real MoonRender library, no OpenGL context, so it can
// run anywhere. It measures what the ECS rewrite is about - creating entities, reading and writing
// the transform row, looking a row up, and removing entities - at a scale where per-object
// bookkeeping used to show up in profiles.
//
// Build: see CMakeLists.txt (scene_bench target).

#include <Core/Engine.h>
#include <Ecs/RenderableOps.h>
#include <Ecs/Scene.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

using Clock = std::chrono::steady_clock;

namespace
{
	double Ms(Clock::time_point a, Clock::time_point b)
	{
		return std::chrono::duration<double, std::milli>(b - a).count();
	}
}

int main(int argc, char** argv)
{
	const int count = argc > 1 ? std::atoi(argv[1]) : 20000;
	if (count <= 0)
	{
		std::printf("usage: scene_bench [entitycount]\n");
		return 1;
	}

	Core::Engine engine;
	Ecs::Scene scene(engine.GetManagers());
	Ecs::TransformManager& transforms = engine.GetTransformManager();
	std::vector<::Ecs::Entity> entities;
	entities.reserve(count);

	// ---- create: entity id + transform row + info row, then a component row on demand -------
	auto t0 = Clock::now();
	double tCreateEntity = 0.0;
	double tAddComponent = 0.0;
	double tSetTransform = 0.0;
	for (int i = 0; i < count; ++i)
	{
		auto s0 = Clock::now();
		::Ecs::Entity const entity = engine.CreateEntity("Actor" + std::to_string(i));
		scene.AddEntity(entity);
		auto s1 = Clock::now();
		Ecs::EnsureRenderable(scene, entity);
		auto s2 = Clock::now();
		transforms.SetLocalPosition(
			transforms.GetInstance(entity), { static_cast<float>(i), 0.0f, 0.0f });
		auto s3 = Clock::now();

		tCreateEntity += Ms(s0, s1);
		tAddComponent += Ms(s1, s2);
		tSetTransform += Ms(s2, s3);
		entities.push_back(entity);
	}
	auto t1 = Clock::now();

	// ---- read: world position out of the transform manager's row --------------------------
	float sum = 0.0f;
	for (::Ecs::Entity const entity : entities)
	{
		sum += transforms.GetWorldPosition(transforms.GetInstance(entity)).x;
	}
	auto t2 = Clock::now();

	// ---- write: local position into the row -----------------------------------------------
	for (::Ecs::Entity const entity : entities)
	{
		transforms.SetLocalPosition(transforms.GetInstance(entity), { 1.0f, 2.0f, 3.0f });
	}
	auto t3 = Clock::now();

	// ---- type lookup: one hash + one index per component ----------------------------------
	size_t found = 0;
	for (::Ecs::Entity const entity : entities)
	{
		found += engine.GetRenderableManager().HasComponent(entity) ? 1 : 0;
	}
	auto t4 = Clock::now();

	// ---- per-frame update: the engine's tick (the deferred destroys) -----------------------
	constexpr int kFrames = 10;
	auto u0 = Clock::now();
	for (int f = 0; f < kFrames; ++f)
	{
		engine.Update(1.0f / 60.0f);
	}
	auto u1 = Clock::now();

	// ---- destroy: every row of the entity, then its id ------------------------------------
	for (::Ecs::Entity const entity : entities)
	{
		scene.RemoveEntity(entity);
		engine.DestroyEntity(entity);
	}
	auto t5 = Clock::now();

	const double create = Ms(t0, t1);
	const double read = Ms(t1, t2);
	const double write = Ms(t2, t3);
	const double lookup = Ms(t3, t4);
	const double update = Ms(u0, u1) / kFrames;
	const double destroy = Ms(t4, t5);
	const double perEntity = (create + read + write + lookup + destroy) / count;

	std::printf("%d entities, %.2f us/entity total\n", count, perEntity * 1000.0);
	std::printf("  create    %8.2f ms  (%6.2f us/entity)\n", create, create / count * 1000.0);
	if (argc > 2)
	{
		std::printf("    CreateEntity   %8.2f ms (%6.2f us/entity)\n", tCreateEntity, tCreateEntity / count * 1000.0);
		std::printf("    AddComponent   %8.2f ms (%6.2f us/entity)\n", tAddComponent, tAddComponent / count * 1000.0);
		std::printf("    SetLocalPos    %8.2f ms (%6.2f us/entity)\n", tSetTransform, tSetTransform / count * 1000.0);
	}
	std::printf("  read      %8.2f ms  (%6.2f us/entity)   checksum %.1f\n", read, read / count * 1000.0, sum);
	std::printf("  write     %8.2f ms  (%6.2f us/entity)\n", write, write / count * 1000.0);
	std::printf("  lookup    %8.2f ms  (%6.2f us/entity)   found %zu\n", lookup, lookup / count * 1000.0, found);
	std::printf("  update    %8.3f ms/frame (%d frames, %.3f us/entity)\n", update, kFrames, update / count * 1000.0);
	std::printf("  destroy   %8.2f ms  (%6.2f us/entity)\n", destroy, destroy / count * 1000.0);
	std::printf("  entities left: %zu, transforms left: %zu\n",
		scene.GetEntities().size(), transforms.GetComponentCount());

	std::fflush(stdout);
	return 0;
}
