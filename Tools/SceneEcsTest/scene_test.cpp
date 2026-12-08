// Headless smoke test for the ECS core (Core::SceneSystem::Scene + the managers).
//
// It links the real MoonRender library and drives a Scene without an OpenGL context: the Scene
// only allocates its BvhService, whose constructor is empty. What it covers is exactly what the
// compile checks cannot:
//
//   * CreateEntity makes an entity id, a transform row and the info row (name / tag / active)
//   * transform reads/writes go through the manager, including parent -> child propagation
//   * the hierarchy is the TransformManager's (parent/children), not an object's
//   * a manager row is made on demand and dropped by its manager
//   * the active flag is the info manager's, inherited down the hierarchy
//   * scene serialization round-trips names, poses and the hierarchy
//   * RemoveEntity releases every row and the id, and takes the children along
//   * CollectGarbages drops members that died behind the scene's back
//
// Build (standalone, after the main build has produced the Release libraries):
//   cmake -S Tools/SceneEcsTest -B Build/SceneEcsTest
//   cmake --build Build/SceneEcsTest --config Release
//   Build/SceneEcsTest/Release/scene_test.exe
//
// It is not part of the main build on purpose: it consumes the built MoonRender.lib, and it is a
// development tool, not something to ship.

#include <Core/SceneSystem/Scene.h>
#include <Ecs/Entity.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/RenderableOps.h>
#include <Ecs/TransformManager.h>

#include <tinyxml2.h>

#include <cstdio>
#include <cstdlib>

#define CHECK(e) do { if (!(e)) { std::printf("FAILED: %s (%s:%d)\n", #e, __FILE__, __LINE__); std::fflush(stdout); std::exit(1); } } while (0)

int main()
{
	using Ecs::Entity;
	using Core::SceneSystem::Scene;

	Ecs::ManagerSet managers;
	Scene* scene = new Scene(managers);   // never destroyed: the Scene dtor frees GPU-side BVH state
	CHECK(scene != nullptr);

	// ---- create -------------------------------------------------------------------------
	Entity const a = scene->CreateEntity("A");
	CHECK(!a.isNull());
	CHECK(scene->HasEntity(a));
	CHECK(scene->GetEntities().size() == 1);
	CHECK(scene->GetEntityInfoManager().GetName(a) == "A");

	auto& transforms = scene->GetTransformManager();
	auto ia = transforms.GetInstance(a);
	CHECK(ia != 0);
	CHECK(transforms.GetComponentCount() == 1);

	// ---- transform goes through the manager ----------------------------------------------
	transforms.SetLocalPosition(ia, { 1.0f, 2.0f, 3.0f });
	CHECK(transforms.GetWorldPosition(ia).x == 1.0f);
	CHECK(transforms.GetWorldPosition(ia).y == 2.0f);

	// ---- hierarchy is the transform row ---------------------------------------------------
	Entity const b = scene->CreateEntity("B");
	Ecs::SetParent(*scene, b, a);
	auto ib = transforms.GetInstance(b);
	transforms.SetLocalPosition(ib, { 0.0f, 1.0f, 0.0f });
	CHECK(transforms.GetWorldPosition(ib).y == 3.0f);   // 2 + 1 through the manager

	// moving the parent moves the child
	transforms.SetLocalPosition(ia, { 10.0f, 0.0f, 0.0f });
	CHECK(transforms.GetWorldPosition(ib).x == 10.0f);
	CHECK(transforms.GetWorldPosition(ib).y == 1.0f);

	CHECK(Ecs::ChildrenOf(*scene, a).size() == 1);
	CHECK(Ecs::ParentOf(*scene, b) == a);
	CHECK(Ecs::ParentOf(*scene, a).isNull());

	// ---- entity rows live in the scene's managers -----------------------------------------
	// Stage S6 of docs/FeatureRebuild.md: there are no component objects, the rows are the truth.
	// This is the renderable one, which is made on demand.
	CHECK(!scene->GetRenderableManager().HasComponent(a));
	Ecs::EnsureRenderable(*scene, a);
	CHECK(scene->GetRenderableManager().HasComponent(a));

	// ---- active: the flag lives in the scene's EntityInfoManager now ---------------------
	Ecs::EntityInfoManager& infos = scene->GetEntityInfoManager();
	CHECK(infos.IsActive(a));
	CHECK(infos.IsActive(b));                              // inherits from its parent
	Ecs::SetActiveRecursive(*scene, a, false);
	CHECK(!infos.IsActiveSelf(a));
	CHECK(!infos.IsActive(a));
	CHECK(!infos.IsActive(b));                             // the ancestor switched it off
	Ecs::SetActiveRecursive(*scene, a, true);
	CHECK(infos.IsActive(a));
	CHECK(infos.IsActive(b));

	// ---- serialization round trip --------------------------------------------------------
	tinyxml2::XMLDocument doc;
	tinyxml2::XMLNode* root = doc.NewElement("root");
	doc.InsertFirstChild(root);
	transforms.SetLocalPosition(ia, { 4.0f, 5.0f, 6.0f });
	scene->OnSerialize(doc, root);

	tinyxml2::XMLNode* sceneNode = root->FirstChildElement("scene");
	CHECK(sceneNode != nullptr);

	// The loaded copy gets storage of its own: the rows are what a ManagerSet is, so two of them
	// are two independent worlds. (In the editor there is one, shared by every scene; a test that
	// wants an isolated copy makes a second one, exactly like this.)
	Ecs::ManagerSet loadedManagers;
	Scene* loaded = new Scene(loadedManagers);
	loaded->OnDeserialize(doc, sceneNode);
	CHECK(loaded->GetEntities().size() == scene->GetEntities().size());

	Entity const loadedA = loaded->FindEntityByName("A");
	CHECK(!loadedA.isNull());
	auto& loadedTransforms = loaded->GetTransformManager();
	CHECK(loadedTransforms.GetWorldPosition(loadedTransforms.GetInstance(loadedA)).x == 4.0f);
	CHECK(loadedTransforms.GetWorldPosition(loadedTransforms.GetInstance(loadedA)).y == 5.0f);
	// ...and the hierarchy came back with it.
	Entity const loadedB = loaded->FindEntityByName("B");
	CHECK(!loadedB.isNull());
	CHECK(Ecs::ParentOf(*loaded, loadedB) == loadedA);

	// ---- a row that is dropped is gone (the manager's own bookkeeping) --------------------
	Entity const c = scene->CreateEntity("C");
	CHECK(!scene->GetRenderableManager().HasComponent(c));
	Ecs::EnsureRenderable(*scene, c);
	CHECK(scene->GetRenderableManager().HasComponent(c));
	scene->GetRenderableManager().Destroy(c);
	CHECK(!scene->GetRenderableManager().HasComponent(c));

	// ---- removal releases the rows, the id and the children -------------------------------
	size_t const transformsBefore = transforms.GetComponentCount();
	CHECK(scene->RemoveEntity(a));
	CHECK(!scene->HasEntity(a));
	CHECK(!scene->HasEntity(b));                           // the child went with its parent
	CHECK(transforms.GetComponentCount() == transformsBefore - 2);
	CHECK(!::Ecs::IsAlive(a));
	CHECK(!::Ecs::IsAlive(b));
	CHECK(scene->RemoveEntity(a) == false);                // already gone

	// ---- garbage collection --------------------------------------------------------------
	// An entity that dies behind the scene's back - a manager-side teardown, say - leaves a stale
	// member until the next Gc, and its id must not stay decodable from the pick table either.
	Entity const d = scene->CreateEntity("D");
	CHECK(scene->HasEntity(d));
	managers.DestroyEntity(d);
	CHECK(!scene->HasEntity(d));
	scene->CollectGarbages();
	CHECK(scene->GetEntities().size() == 1);               // only C is left
	CHECK(scene->EntityOfEntityIndex(::Ecs::GetEntityIndex(d)).isNull());

	std::printf("OK\n");
	std::fflush(stdout);

	// Skip the Scene destructors (GPU-side state) - everything that matters was checked above.
	std::_Exit(0);
}
