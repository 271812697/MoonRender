// Headless benchmark for the new ECS layer: Ecs::ManagerSet (the managers) + Ecs::Scene (entity set).
//
//   ecs2_bench [entityCount]
//
// An entity is an id, component data is a row in a manager owned by the ManagerSet, and a scene is a
// list of ids - so the hot paths are "iterate the scene's entity list, resolve one instance,
// read a column".

#include <Ecs/Scene.h>
#include <Ecs/ManagerSet.h>

#include <chrono>
#include <cstdio>
#include <cstdlib>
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
		std::printf("usage: ecs2_bench [entityCount]\n");
		return 1;
	}

	Ecs::ManagerSet managers;
	Ecs::Scene scene(managers);
	auto& transforms = managers.GetTransformManager();
	auto& renderables = managers.GetRenderableManager();

	std::vector<Ecs::Entity> entities;
	entities.reserve(count);

	// ---- create: entity id + transform row ------------------------------------------------
	auto t0 = Clock::now();
	for (int i = 0; i < count; ++i)
	{
		entities.push_back(managers.CreateEntityWithTransform());
		transforms.SetLocalPosition(transforms.GetInstance(entities.back()), { static_cast<float>(i), 0.0f, 0.0f });
	}
	auto t1 = Clock::now();

	// ---- scene membership + a renderable row ----------------------------------------------
	for (Ecs::Entity e : entities)
	{
		scene.AddEntity(e);
		managers.GetRenderableManager().Create(e);
	}
	auto t2 = Clock::now();

	// ---- read: resolve the instance, read the world position -----------------------------
	float sum = 0.0f;
	for (Ecs::Entity e : scene.GetEntities())
	{
		auto const i = transforms.GetInstance(e);
		if (i) sum += transforms.GetWorldPosition(i).x;
	}
	auto t3 = Clock::now();

	// ---- write ----------------------------------------------------------------------------
	for (Ecs::Entity e : scene.GetEntities())
	{
		auto const i = transforms.GetInstance(e);
		if (i) transforms.SetLocalPosition(i, { 1.0f, 2.0f, 3.0f });
	}
	auto t4 = Clock::now();

	// ---- renderable lookup ----------------------------------------------------------------
	size_t models = 0;
	for (Ecs::Entity e : scene.GetEntities())
	{
		auto const i = renderables.GetInstance(e);
		if (i) models += renderables.GetModel(i) == nullptr ? 1 : 0;
	}
	auto t5 = Clock::now();

	// ---- destroy: components through the manager set, membership through the scene --------------
	for (Ecs::Entity e : entities)
	{
		managers.DestroyEntity(e);
	}
	auto t6 = Clock::now();
	scene.Gc();
	auto t7 = Clock::now();

	std::printf("%d entities\n", count);
	std::printf("  create    %8.2f ms  (%6.2f us/entity)\n", Ms(t0, t1), Ms(t0, t1) / count * 1000.0);
	std::printf("  add+render%8.2f ms  (%6.2f us/entity)\n", Ms(t1, t2), Ms(t1, t2) / count * 1000.0);
	std::printf("  read      %8.2f ms  (%6.2f us/entity)  checksum %.1f\n", Ms(t2, t3), Ms(t2, t3) / count * 1000.0, sum);
	std::printf("  write     %8.2f ms  (%6.2f us/entity)\n", Ms(t3, t4), Ms(t3, t4) / count * 1000.0);
	std::printf("  lookup    %8.2f ms  (%6.2f us/entity)  models %zu\n", Ms(t4, t5), Ms(t4, t5) / count * 1000.0, models);
	std::printf("  destroy   %8.2f ms  (%6.2f us/entity)\n", Ms(t5, t6), Ms(t5, t6) / count * 1000.0);
	std::printf("  scene gc  %8.2f ms\n", Ms(t6, t7));
	std::printf("  left: entities %zu, transforms %zu, renderables %zu\n",
		scene.GetEntityCount(), transforms.GetComponentCount(), renderables.GetComponentCount());

	std::fflush(stdout);
	std::_Exit(0);
}
