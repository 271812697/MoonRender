// Headless smoke test for the ECS core (Core::ECS + Core::SceneSystem::Scene).
//
// It links the real MoonRender library and drives a Scene without an OpenGL context: the Scene
// only allocates its BvhService, whose constructor is empty. What it covers is exactly what the
// compile checks cannot:
//
//   * Actor creation allocates an Entity and attaches a transform row in TransformManager
//   * transform reads/writes go through the manager, including parent -> child propagation
//   * components live in the scene's ComponentStore<T>, not in the Actor
//   * AddComponent is idempotent, HasComponent/GetComponents see the stores
//   * hierarchy bookkeeping (parent/children) still works
//   * scene serialization round-trips (names, transform values, components)
//   * destroying an actor releases its manager rows and its entity -> actor entry
//
// Build (standalone, after the main build has produced the Release libraries):
//   cmake -S Tools/SceneEcsTest -B Build/SceneEcsTest
//   cmake --build Build/SceneEcsTest --config Release
//   Build/SceneEcsTest/Release/scene_test.exe
//
// It is not part of the main build on purpose: it consumes the built MoonRender.lib, and it is a
// development tool, not something to ship.

#include <Core/SceneSystem/Scene.h>
#include <Core/ECS/Components/CModelRenderer.h>
#include <Core/ECS/Managers/TransformManager.h>

#include <tinyxml2.h>

#include <cstdio>
#include <cstdlib>

#define CHECK(e) do { if (!(e)) { std::printf("FAILED: %s (%s:%d)\n", #e, __FILE__, __LINE__); std::fflush(stdout); std::exit(1); } } while (0)

int main()
{
	using Core::ECS::Entity;
	using Core::SceneSystem::Scene;

	Ecs::ManagerSet managers;
	Scene* scene = new Scene(managers);   // never destroyed: the Scene dtor frees GPU-side BVH state
	CHECK(scene != nullptr);

	// ---- create -------------------------------------------------------------------------
	Core::ECS::Actor& a = scene->CreateActor("A");
	Entity ea = a.GetEntity();
	CHECK(!ea.isNull());
	CHECK(scene->GetActor(ea) == &a);
	CHECK(scene->GetEntities().size() == 1);

	auto& transforms = scene->GetTransformManager();
	auto ia = transforms.GetInstance(ea);
	CHECK(ia != 0);
	CHECK(transforms.GetComponentCount() == 1);

	// ---- transform goes through the manager ----------------------------------------------
	a.transform.SetLocalPosition({ 1.0f, 2.0f, 3.0f });
	CHECK(a.transform.GetWorldPosition().x == 1.0f);
	CHECK(transforms.GetWorldPosition(ia).y == 2.0f);

	Core::ECS::Actor& b = scene->CreateActor("B");
	b.SetParent(a);
	b.transform.SetLocalPosition({ 0.0f, 1.0f, 0.0f });
	CHECK(b.transform.GetWorldPosition().y == 3.0f);   // 2 + 1 through the manager

	// moving the parent moves the child
	a.transform.SetLocalPosition({ 10.0f, 0.0f, 0.0f });
	CHECK(b.transform.GetWorldPosition().x == 10.0f);
	CHECK(b.transform.GetWorldPosition().y == 1.0f);

	// ---- components live in the scene's store --------------------------------------------
	auto& modelRenderer = a.AddComponent<Core::ECS::Components::CModelRenderer>();
	CHECK(a.GetComponent<Core::ECS::Components::CModelRenderer>() == &modelRenderer);
	CHECK(a.HasComponent("Model Renderer"));
	CHECK(a.GetComponents().size() == 2);              // transform + model renderer

	// adding twice returns the same object
	auto& again = a.AddComponent<Core::ECS::Components::CModelRenderer>();
	CHECK(&again == &modelRenderer);

	// ---- hierarchy bookkeeping -----------------------------------------------------------
	CHECK(a.GetChildren().size() == 1);
	CHECK(b.GetParent() == &a);

	// ---- active: the flag lives in the scene's EntityInfoManager now ---------------------
	CHECK(a.IsActive());
	CHECK(b.IsActive());                                   // inherits from its parent
	a.SetActive(false);
	CHECK(!a.IsSelfActive());
	CHECK(!a.IsActive());
	CHECK(!b.IsActive());                                  // the ancestor switched it off
	a.SetActive(true);
	CHECK(a.IsActive());
	CHECK(b.IsActive());

	// ---- serialization round trip --------------------------------------------------------
	tinyxml2::XMLDocument doc;
	tinyxml2::XMLNode* root = doc.NewElement("root");
	doc.InsertFirstChild(root);
	a.transform.SetLocalPosition({ 4.0f, 5.0f, 6.0f });
	scene->OnSerialize(doc, root);

	tinyxml2::XMLNode* sceneNode = root->FirstChildElement("scene");
	CHECK(sceneNode != nullptr);

	// The loaded copy gets storage of its own: the component rows are what a ManagerSet is, so
	// two of them are two independent worlds. (In the editor there is one, shared by every
	// scene; a test that wants an isolated copy makes a second one, exactly like this.)
	Ecs::ManagerSet loadedManagers;
	Scene* loaded = new Scene(loadedManagers);
	loaded->OnDeserialize(doc, sceneNode);
	CHECK(loaded->GetActors().size() == scene->GetActors().size());

	Core::ECS::Actor* loadedA = loaded->FindActorByName("A");
	CHECK(loadedA != nullptr);
	CHECK(loadedA->transform.GetWorldPosition().x == 4.0f);
	CHECK(loadedA->transform.GetWorldPosition().y == 5.0f);
	CHECK(loadedA->GetComponent<Core::ECS::Components::CModelRenderer>() != nullptr);

	// ---- component removal releases the store entry --------------------------------------
	Core::ECS::Actor& c = scene->CreateActor("C");
	auto& cRenderer = c.AddComponent<Core::ECS::Components::CModelRenderer>();
	CHECK(c.HasComponent("Model Renderer"));
	CHECK(c.RemoveComponent<Core::ECS::Components::CModelRenderer>());
	CHECK(c.GetComponent<Core::ECS::Components::CModelRenderer>() == nullptr);
	CHECK(!c.HasComponent("Model Renderer"));
	CHECK(!c.RemoveComponent<Core::ECS::Components::CModelRenderer>());   // already gone

	// ---- an actor can leave the scene and come back --------------------------------------
	Entity ec = c.GetEntity();
	c.transform.SetLocalPosition({ 7.0f, 8.0f, 9.0f });
	scene->RemoveActor(&c);
	CHECK(c.GetScene() == nullptr);
	CHECK(scene->GetActor(ec) == nullptr);
	c.transform.SetLocalPosition({ 1.0f, 1.0f, 1.0f });   // detached: the staging transform
	CHECK(c.transform.GetWorldPosition().y == 1.0f);
	scene->AddActor(&c);
	CHECK(c.GetScene() == scene);
	CHECK(scene->GetActor(ec) == &c);
	CHECK(c.transform.GetWorldPosition().y == 1.0f);      // back on the manager's row

	// ---- garbage collection --------------------------------------------------------------
	c.MarkAsDestroy();
	CHECK(!c.IsAlive());
	scene->CollectGarbages();
	CHECK(scene->GetActor(ec) == nullptr);
	CHECK(scene->GetEntities().size() == 2);              // A and B are left

	// ---- removal releases the manager rows -----------------------------------------------
	size_t const transformsBefore = transforms.GetComponentCount();
	Entity eb = b.GetEntity();
	scene->DestroyActor(b);
	CHECK(scene->GetActor(eb) == nullptr);
	CHECK(transforms.GetComponentCount() == transformsBefore - 1);

	scene->DestroyActor(a);
	CHECK(transforms.GetComponentCount() == 0);
	CHECK(scene->GetEntities().empty());

	std::printf("OK\n");
	std::fflush(stdout);

	// Skip the Scene destructors (GPU-side state) - everything that matters was checked above.
	std::_Exit(0);
}
