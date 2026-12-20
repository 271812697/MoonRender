// Headless smoke test for the engine/scene split (Core::Engine + Ecs::Scene + the managers).
//
// It links the real MoonRender library and drives the engine without an OpenGL context. What it
// covers is exactly what the compile checks cannot:
//
//   * Engine::CreateEntity makes an entity id, a transform row and the info row (name / tag /
//     active); the scene only lists it
//   * transform reads/writes go through the manager, including parent -> child propagation
//   * the hierarchy is the TransformManager's (parent/children), not an object's
//   * a manager row is made on demand and dropped by its manager
//   * the active flag is the info manager's, inherited down the hierarchy
//   * scene serialization round-trips names, poses and the hierarchy
//   * DestroyEntity releases the row and the id; the scene removes membership
//   * the scene's DestroyEntityTree helper takes the children along
//   * Gc drops members that died behind the scene's back
//
// Build (standalone, after the main build has produced the Release libraries):
//   cmake -S Tools/SceneEcsTest -B Build/SceneEcsTest
//   cmake --build Build/SceneEcsTest --config Release
//   Build/SceneEcsTest/Release/scene_test.exe
//
// It is not part of the main build on purpose: it consumes the built MoonRender.lib, and it is a
// development tool, not something to ship.

#include <Core/Engine.h>
#include <Core/SceneSystem/SceneSerializer.h>
#include <Core/SceneSystem/SceneUtils.h>
#include <Ecs/Entity.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/RenderableOps.h>
#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>

#include <tinyxml2.h>

#include <cstdio>
#include <cstdlib>

#define CHECK(e) do { if (!(e)) { std::printf("FAILED: %s (%s:%d)\n", #e, __FILE__, __LINE__); std::fflush(stdout); std::exit(1); } } while (0)

int main()
{
	using Ecs::Entity;

	Core::Engine engine;
	Ecs::Scene scene(engine.GetManagers());
	Ecs::TransformManager& transforms = engine.GetTransformManager();

	// ---- create: the engine makes the entity, the scene only lists it --------------------
	Entity const a = engine.CreateEntity("A");
	CHECK(!a.isNull());
	CHECK(!scene.HasEntity(a));                              // the engine does not enter scenes
	scene.AddEntity(a);
	CHECK(scene.HasEntity(a));
	CHECK(scene.GetEntities().size() == 1);
	CHECK(engine.GetEntityInfoManager().GetName(a) == "A");

	auto ia = transforms.GetInstance(a);
	CHECK(ia != 0);
	CHECK(transforms.GetComponentCount() == 1);

	// ---- transform goes through the manager ----------------------------------------------
	transforms.SetLocalPosition(ia, { 1.0f, 2.0f, 3.0f });
	CHECK(transforms.GetWorldPosition(ia).x == 1.0f);
	CHECK(transforms.GetWorldPosition(ia).y == 2.0f);

	// ---- hierarchy is the transform row ---------------------------------------------------
	Entity const b = engine.CreateEntity("B");
	scene.AddEntity(b);
	Ecs::SetParent(scene, b, a);
	auto ib = transforms.GetInstance(b);
	transforms.SetLocalPosition(ib, { 0.0f, 1.0f, 0.0f });
	CHECK(transforms.GetWorldPosition(ib).y == 3.0f);   // 2 + 1 through the manager

	// moving the parent moves the child
	transforms.SetLocalPosition(ia, { 10.0f, 0.0f, 0.0f });
	CHECK(transforms.GetWorldPosition(ib).x == 10.0f);
	CHECK(transforms.GetWorldPosition(ib).y == 1.0f);

	CHECK(Ecs::ChildrenOf(scene, a).size() == 1);
	CHECK(Ecs::ParentOf(scene, b) == a);
	CHECK(Ecs::ParentOf(scene, a).isNull());

	// ---- entity rows live in the engine's managers -----------------------------------------
	// Stage S6 of docs/FeatureRebuild.md: there are no component objects, the rows are the truth.
	// This is the renderable one, which is made on demand.
	CHECK(!engine.GetRenderableManager().HasComponent(a));
	Ecs::EnsureRenderable(scene, a);
	CHECK(engine.GetRenderableManager().HasComponent(a));

	// ---- active: the flag lives in the engine's EntityInfoManager now ---------------------
	Ecs::EntityInfoManager& infos = engine.GetEntityInfoManager();
	CHECK(infos.IsActive(a));
	CHECK(infos.IsActive(b));                              // inherits from its parent
	Ecs::SetActiveRecursive(scene, a, false);
	CHECK(!infos.IsActiveSelf(a));
	CHECK(!infos.IsActive(a));
	CHECK(!infos.IsActive(b));                             // the ancestor switched it off
	Ecs::SetActiveRecursive(scene, a, true);
	CHECK(infos.IsActive(a));
	CHECK(infos.IsActive(b));

	// ---- serialization round trip --------------------------------------------------------
	tinyxml2::XMLDocument doc;
	tinyxml2::XMLNode* root = doc.NewElement("root");
	doc.InsertFirstChild(root);
	transforms.SetLocalPosition(ia, { 4.0f, 5.0f, 6.0f });
	Core::SceneSystem::SceneSerializer::Serialize(scene, doc, root);

	tinyxml2::XMLNode* sceneNode = root->FirstChildElement("scene");
	CHECK(sceneNode != nullptr);

	// The loaded copy gets storage of its own: the rows are what an Engine is, so two of them
	// are two independent worlds. (In the editor there is one, shared by every scene; a test that
	// wants an isolated copy makes a second one, exactly like this.)
	Core::Engine loadedEngine;
	Ecs::Scene loaded(loadedEngine.GetManagers());
	Core::SceneSystem::SceneSerializer::Deserialize(loadedEngine, loaded, doc, sceneNode);
	CHECK(loaded.GetEntities().size() == scene.GetEntities().size());

	Entity const loadedA = loaded.FindEntityByName("A");
	CHECK(!loadedA.isNull());
	Ecs::TransformManager& loadedTransforms = loadedEngine.GetTransformManager();
	CHECK(loadedTransforms.GetWorldPosition(loadedTransforms.GetInstance(loadedA)).x == 4.0f);
	CHECK(loadedTransforms.GetWorldPosition(loadedTransforms.GetInstance(loadedA)).y == 5.0f);
	// ...and the hierarchy came back with it.
	Entity const loadedB = loaded.FindEntityByName("B");
	CHECK(!loadedB.isNull());
	CHECK(Ecs::ParentOf(loaded, loadedB) == loadedA);

	// ---- a row that is dropped is gone (the manager's own bookkeeping) --------------------
	Entity const c = engine.CreateEntity("C");
	scene.AddEntity(c);
	CHECK(!engine.GetRenderableManager().HasComponent(c));
	Ecs::EnsureRenderable(scene, c);
	CHECK(engine.GetRenderableManager().HasComponent(c));
	engine.GetRenderableManager().Destroy(c);
	CHECK(!engine.GetRenderableManager().HasComponent(c));

	// ---- destroying a parent through the engine leaves the child alive ---------------------
	// Filament's destroy semantics: the transform row goes, the child is rebased to a root.
	Entity const parent = engine.CreateEntity("Parent");
	Entity const child = engine.CreateEntity("Child");
	scene.AddEntity(parent);
	scene.AddEntity(child);
	Ecs::SetParent(scene, child, parent);
	{
		Ecs::TransformManager::Instance const childInstance = transforms.GetInstance(child);
		transforms.SetLocalPosition(childInstance, { 3.0f, 4.0f, 5.0f });
		float const worldY = transforms.GetWorldPosition(childInstance).y;
		engine.DestroyEntity(parent);
		CHECK(!Ecs::IsAlive(parent));
		CHECK(Ecs::IsAlive(child));
		CHECK(transforms.GetParent(transforms.GetInstance(child)) == 0);
		CHECK(transforms.GetWorldPosition(transforms.GetInstance(child)).y == worldY);
	}

	// ---- the scene helper destroys the subtree and its membership --------------------------
	size_t const transformsBefore = transforms.GetComponentCount();
	CHECK(Core::SceneSystem::DestroyEntityTree(engine, scene, a));
	CHECK(!scene.HasEntity(a));
	CHECK(!scene.HasEntity(b));                           // the child went with its parent
	CHECK(transforms.GetComponentCount() == transformsBefore - 2);
	CHECK(!::Ecs::IsAlive(a));
	CHECK(!::Ecs::IsAlive(b));
	CHECK(!Core::SceneSystem::DestroyEntityTree(engine, scene, a)); // already gone

	// ---- garbage collection --------------------------------------------------------------
	// An entity that dies behind the scene's back - an engine-side teardown, say - leaves a stale
	// member until the next Gc, and its id must not stay decodable from the pick table either.
	Entity const d = engine.CreateEntity("D");
	scene.AddEntity(d);
	CHECK(scene.HasEntity(d));
	engine.DestroyEntity(d);
	CHECK(!scene.HasEntity(d));
	scene.Gc();
	CHECK(scene.EntityOfEntityIndex(::Ecs::GetEntityIndex(d)).isNull());

	// The scene still has the child from the parent test.
	CHECK(scene.HasEntity(child));

	std::printf("OK\n");
	std::fflush(stdout);
	return 0;
}
