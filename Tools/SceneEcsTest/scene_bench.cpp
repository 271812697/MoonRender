// Headless benchmark for the refactored scene storage.
//
// Same constraints as scene_test: links the real MoonRender library, no OpenGL context, so it can
// run anywhere. It measures what the ECS refactor is about - creating entities, reading and
// writing component data, looking components up by type, and destroying entities - at a scale
// where the old "component lives in the Actor, lookup is a linear dynamic_cast scan" design
// showed up in profiles.
//
// Build: see CMakeLists.txt (scene_bench target).

#include <Core/SceneSystem/Scene.h>
#include <Core/ECS/Components/CModelRenderer.h>

#include <Ecs/ManagerSet.h>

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
	if (argc > 1 && std::string(argv[1]) == "ctor")
	{
		// Isolate the Actor constructor (entity + transform member) from Scene::CreateActor.
		const int n = argc > 2 ? std::atoi(argv[2]) : 20000;
		static bool playing = false;
		std::vector<Core::ECS::Actor*> actors;
		actors.reserve(n);
		auto s = Clock::now();
		for (int i = 0; i < n; ++i)
		{
			actors.push_back(new Core::ECS::Actor(i, "A" + std::to_string(i), "Tag", playing));
		}
		auto e = Clock::now();
		std::printf("new Actor x%d: %.2f ms (%.2f us/entity)\n", n, Ms(s, e), Ms(s, e) / n * 1000.0);

		auto s2 = Clock::now();
		for (Core::ECS::Actor* actor : actors)
		{
			delete actor;
		}
		auto e2 = Clock::now();
		std::printf("delete Actor x%d: %.2f ms (%.2f us/entity)\n", n, Ms(s2, e2), Ms(s2, e2) / n * 1000.0);
		std::fflush(stdout);
		std::_Exit(0);
	}

	if (argc > 1 && (std::string(argv[1]) == "set" || std::string(argv[1]) == "add"))
	{
		// Split Scene::CreateActor into its two halves: attaching the transform to the manager
		// (SetScene) and the scene bookkeeping (AddActor).
		const bool onlySet = std::string(argv[1]) == "set";
		const int n = argc > 2 ? std::atoi(argv[2]) : 20000;
		static bool playing = false;
		Ecs::ManagerSet managers;
		Core::SceneSystem::Scene* scene = new Core::SceneSystem::Scene(managers);
		std::vector<Core::ECS::Actor*> actors;
		actors.reserve(n);
		for (int i = 0; i < n; ++i)
		{
			actors.push_back(new Core::ECS::Actor(i, "A" + std::to_string(i), "Tag", playing));
		}

		auto s = Clock::now();
		for (Core::ECS::Actor* actor : actors)
		{
			if (onlySet)
			{
				actor->SetScene(*scene);
			}
			else
			{
				scene->AddActor(actor);
			}
		}
		auto e = Clock::now();
		std::printf("%s x%d: %.2f ms (%.2f us/entity)\n", onlySet ? "SetScene" : "AddActor", n,
			Ms(s, e), Ms(s, e) / n * 1000.0);
		std::fflush(stdout);
		std::_Exit(0);
	}

	const int count = argc > 1 ? std::atoi(argv[1]) : 20000;
	if (count <= 0)
	{
		std::printf("usage: scene_bench [entitycount]\n");
		return 1;
	}

	Ecs::ManagerSet managers;
	Core::SceneSystem::Scene* scene = new Core::SceneSystem::Scene(managers);
	std::vector<Core::ECS::Actor*> actors;
	actors.reserve(count);

	// ---- create: entity + transform row + one component -----------------------------------
	auto t0 = Clock::now();
	double tCreateActor = 0.0;
	double tAddComponent = 0.0;
	double tSetTransform = 0.0;
	for (int i = 0; i < count; ++i)
	{
		auto s0 = Clock::now();
		Core::ECS::Actor& actor = scene->CreateActor("Actor" + std::to_string(i));
		auto s1 = Clock::now();
		actor.AddComponent<Core::ECS::Components::CModelRenderer>();
		auto s2 = Clock::now();
		actor.transform.SetLocalPosition({ static_cast<float>(i), 0.0f, 0.0f });
		auto s3 = Clock::now();

		tCreateActor += Ms(s0, s1);
		tAddComponent += Ms(s1, s2);
		tSetTransform += Ms(s2, s3);
		actors.push_back(&actor);
	}
	auto t1 = Clock::now();

	// ---- read: world position out of the transform manager's row --------------------------
	float sum = 0.0f;
	for (Core::ECS::Actor* actor : actors)
	{
		sum += actor->transform.GetWorldPosition().x;
	}
	auto t2 = Clock::now();

	// ---- write: local position into the row -----------------------------------------------
	for (Core::ECS::Actor* actor : actors)
	{
		actor->transform.SetLocalPosition({ 1.0f, 2.0f, 3.0f });
	}
	auto t3 = Clock::now();

	// ---- type lookup: one hash + one index per component ----------------------------------
	size_t found = 0;
	for (Core::ECS::Actor* actor : actors)
	{
		found += actor->GetComponent<Core::ECS::Components::CModelRenderer>() != nullptr ? 1 : 0;
	}
	auto t4 = Clock::now();

	// ---- per-frame update: Scene::Update -> every actor's OnUpdate -> every component ------
	constexpr int kFrames = 10;
	auto u0 = Clock::now();
	for (int f = 0; f < kFrames; ++f)
	{
		scene->Update(1.0f / 60.0f);
	}
	auto u1 = Clock::now();

	// ---- destroy: entity, component store row, transform row ------------------------------
	for (Core::ECS::Actor* actor : actors)
	{
		scene->DestroyActor(*actor);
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
		std::printf("    CreateActor    %8.2f ms (%6.2f us/entity)\n", tCreateActor, tCreateActor / count * 1000.0);
		std::printf("    AddComponent   %8.2f ms (%6.2f us/entity)\n", tAddComponent, tAddComponent / count * 1000.0);
		std::printf("    SetLocalPos    %8.2f ms (%6.2f us/entity)\n", tSetTransform, tSetTransform / count * 1000.0);
	}
	std::printf("  read      %8.2f ms  (%6.2f us/entity)   checksum %.1f\n", read, read / count * 1000.0, sum);
	std::printf("  write     %8.2f ms  (%6.2f us/entity)\n", write, write / count * 1000.0);
	std::printf("  lookup    %8.2f ms  (%6.2f us/entity)   found %zu\n", lookup, lookup / count * 1000.0, found);
	std::printf("  update    %8.3f ms/frame (%d frames, %.3f us/entity)\n", update, kFrames, update / count * 1000.0);
	std::printf("  destroy   %8.2f ms  (%6.2f us/entity)\n", destroy, destroy / count * 1000.0);
	std::printf("  entities left: %zu, transforms left: %zu\n",
		scene->GetEntities().size(), scene->GetTransformManager().GetComponentCount());

	std::fflush(stdout);
	std::_Exit(0);
}
