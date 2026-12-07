// Headless test for the new ECS layer: Ecs::ManagerSet (the managers) + Ecs::Scene (a set of entities).
//
// It links the real MoonRender library (no OpenGL context needed) and checks the shape:
// Entity is just an id, the managers create rows for it, a scene only tracks membership, and an
// entity can be in several scenes with a single set of component rows.
//
// Build/run: see CMakeLists.txt (ecs2_test target).

#include <Ecs/Scene.h>
#include <Ecs/ManagerSet.h>
#include <Ecs/RenderableManager.h>
#include <Ecs/ReflectionProbeData.h>

#include <Core/Rendering/PostProcess/BloomEffect.h>

#include <cstdio>
#include <cstdlib>

#define CHECK(e) do { if (!(e)) { std::printf("FAILED: %s (%s:%d)\n", #e, __FILE__, __LINE__); std::fflush(stdout); std::exit(1); } } while (0)

int main()
{
	// ---- the managers belong to the ManagerSet, not to a scene --------------------------------
	Ecs::ManagerSet managers;
	Ecs::Scene sceneA(managers);
	Ecs::Scene sceneB(managers);

	auto& transforms = managers.GetTransformManager();
	auto& renderables = managers.GetRenderableManager();
	auto& lights = managers.GetLightManager();
	auto& cameras = managers.GetCameraManager();
	auto& materials = managers.GetMaterialManager();

	// ---- Entity is just an id ------------------------------------------------------------
	Ecs::Entity e = managers.CreateEntityWithTransform();
	CHECK(!e.isNull());
	CHECK(Ecs::IsAlive(e));
	CHECK(transforms.GetComponentCount() == 1);
	auto i = transforms.GetInstance(e);
	CHECK(i != 0);
	CHECK(transforms.GetEntity(i) == e);

	// ---- a scene is a set of entities; the same entity can be in two scenes --------------
	sceneA.AddEntity(e);
	sceneB.AddEntity(e);
	CHECK(sceneA.HasEntity(e));
	CHECK(sceneB.HasEntity(e));
	CHECK(sceneA.GetEntityCount() == 1);
	CHECK(sceneB.GetEntityCount() == 1);

	// ---- the data lives in the columns ---------------------------------------------------
	transforms.SetLocalPosition(i, { 1.0f, 2.0f, 3.0f });
	CHECK(transforms.GetWorldPosition(i).x == 1.0f);
	// FMatrix4 is row-major with the translation in data[3], data[7], data[11]
	CHECK(transforms.GetWorldMatrix(i).data[3] == 1.0f);
	CHECK(transforms.GetWorldMatrix(i).data[7] == 2.0f);

	// ---- hierarchy: parent -> child world propagation ------------------------------------
	Ecs::Entity child = managers.CreateEntityWithTransform();
	sceneA.AddEntity(child);
	auto ci = transforms.GetInstance(child);
	CHECK(transforms.GetParent(ci) == 0);
	transforms.SetParent(ci, transforms.GetInstance(e));
	CHECK(transforms.GetParent(ci) == transforms.GetInstance(e));

	transforms.SetLocalPosition(ci, { 0.0f, 1.0f, 0.0f });
	CHECK(transforms.GetWorldPosition(ci).y == 3.0f);   // 2 + 1

	transforms.SetLocalPosition(i, { 10.0f, 0.0f, 0.0f });
	CHECK(transforms.GetWorldPosition(ci).x == 10.0f);  // follows the parent

	// ---- renderable: SoA columns ---------------------------------------------------------
	managers.GetRenderableManager().Create(child);
	auto ri = renderables.GetInstance(child);
	CHECK(ri != 0);
	CHECK(renderables.GetModel(ri) == nullptr);
	renderables.SetFrustumBehaviour(ri, Ecs::RenderableManager::EFrustumBehaviour::MESH_BOUNDS);
	CHECK(renderables.GetFrustumBehaviour(ri) == Ecs::RenderableManager::EFrustumBehaviour::MESH_BOUNDS);

	// ---- light: manager-owned payload + TransformRef into the transform column ------------
	managers.GetLightManager().Create(child, transforms);
	auto li = lights.GetInstance(child);
	CHECK(li != 0);
	lights.GetLight(li).intensity = 2.0f;
	CHECK(lights.GetLight(li).intensity == 2.0f);
	// the parent moved to y = 0, so the child's world y is its local 1
	CHECK(lights.GetLight(li).transform->GetWorldPosition().y == 1.0f);
	transforms.SetLocalPosition(ci, { 0.0f, 5.0f, 0.0f });
	CHECK(lights.GetLight(li).transform->GetWorldPosition().y == 5.0f);

	// ---- camera: same link, the payload computes its matrices from that pose -------------
	managers.GetCameraManager().Create(e, transforms);
	auto cai = cameras.GetInstance(e);
	CHECK(cai != 0);
	CHECK(cameras.GetCamera(cai).GetTransform().GetWorldPosition().x == 10.0f);

	// ---- post process: manager-owned stack -----------------------------------------------
	managers.GetPostProcessManager().Create(e);
	auto ppi = managers.GetPostProcessManager().GetInstance(e);
	CHECK(ppi != 0);
	auto& stack = managers.GetPostProcessManager().GetStack(ppi);
	using BloomStack = ::Core::Rendering::PostProcess::BloomEffect;
	using BloomConfig = ::Core::Rendering::PostProcess::BloomSettings;
	stack.Get<BloomStack, BloomConfig>().enabled = true;
	bool const bloomEnabled = stack.Get<BloomStack, BloomConfig>().enabled;
	CHECK(bloomEnabled);

	// ---- material: manager-owned payload -------------------------------------------------
	managers.GetMaterialManager().Create(e);
	auto mi = materials.GetInstance(e);
	CHECK(mi != 0);
	materials.Get(mi).userMatrix.data[3] = 7.0f;
	CHECK(materials.Get(mi).userMatrix.data[3] == 7.0f);

	// ---- reflection probe: manager-owned payload, GPU objects made on first use -----------
	// The row must be creatable without a GL context: nothing is allocated until a render pass
	// prepares the probe, so this test can own one in a headless process.
	auto& probes = managers.GetReflectionProbeManager();
	probes.Create(e);
	auto pri = probes.GetInstance(e);
	CHECK(pri != 0);
	CHECK(probes.HasComponent(e));
	{
		auto& probe = probes.GetData(pri);
		probe.SetRefreshMode(Ecs::ReflectionProbeData::ERefreshMode::ON_DEMAND);
		probe.SetCaptureSpeed(Ecs::ReflectionProbeData::ECaptureSpeed::THREE_FACES);
		probe.SetCubemapResolution(256);
		probe.SetBrightness(2.0f);
		probe.SetInfluencePolicy(Ecs::ReflectionProbeData::EInfluencePolicy::LOCAL);
		probe.SetInfluenceSize({ 4.0f, 5.0f, 6.0f });
		probe.SetCapturePosition({ 0.0f, 0.5f, 0.0f });
		probe.SetBoxProjection(true);

		CHECK(probe.GetRefreshMode() == Ecs::ReflectionProbeData::ERefreshMode::ON_DEMAND);
		CHECK(probe.GetCaptureSpeed() == Ecs::ReflectionProbeData::ECaptureSpeed::THREE_FACES);
		CHECK(probe.GetCubemapResolution() == 256u);
		CHECK(probe.GetBrightness() == 2.0f);
		CHECK(probe.GetInfluencePolicy() == Ecs::ReflectionProbeData::EInfluencePolicy::LOCAL);
		CHECK(probe.GetInfluenceSize().y == 5.0f);
		CHECK(probe.GetCapturePosition().y == 0.5f);
		CHECK(probe.IsBoxProjectionEnabled());
		CHECK(probe.IsDoubleBuffered());                     // THREE_FACES captures progressively
	}
	// on demand and nothing requested: no faces this frame
	CHECK(probes.GetData(pri).GetCaptureFaceIndices().empty());
	// a forced capture is six faces at once
	probes.GetData(pri).RequestCapture(true);
	auto probeFaces = probes.GetData(pri).GetCaptureFaceIndices();
	CHECK(probeFaces.size() == 6);
	CHECK(probeFaces.front() == 0);
	CHECK(probeFaces.back() == 5);

	probes.Destroy(e);
	CHECK(!probes.HasComponent(e));
	CHECK(probes.GetComponentCount() == 0);

	// ---- entity info: the editor-facing data (name/tag/active) --------------------------
	// Every entity can carry one row; the render loops ask it for "is this thing on"
	// instead of going through the editor object.
	auto& infos = managers.GetEntityInfoManager();
	Ecs::Entity infoEntity = managers.CreateEntityWithTransform();
	infos.Create(infoEntity, "Wall", "Geometry");
	CHECK(infos.HasComponent(infoEntity));
	CHECK(infos.GetName(infoEntity) == "Wall");
	CHECK(infos.GetTag(infoEntity) == "Geometry");
	CHECK(infos.IsActiveSelf(infoEntity));
	CHECK(infos.IsActive(infoEntity));

	infos.SetName(infoEntity, "Floor");
	infos.SetTag(infoEntity, "Structure");
	CHECK(infos.GetName(infoEntity) == "Floor");
	CHECK(infos.GetTag(infoEntity) == "Structure");

	infos.SetActiveSelf(infoEntity, false);
	CHECK(!infos.IsActiveSelf(infoEntity));
	CHECK(!infos.IsActive(infoEntity));
	infos.SetActiveSelf(infoEntity, true);
	CHECK(infos.IsActive(infoEntity));

	// an ancestor's flag hides the whole subtree: the walk uses the transform hierarchy
	Ecs::Entity infoParent = managers.CreateEntityWithTransform();
	Ecs::Entity infoChild = managers.CreateEntityWithTransform();
	infos.Create(infoParent, "Group");
	infos.Create(infoChild, "Child");
	transforms.SetParent(transforms.GetInstance(infoChild), transforms.GetInstance(infoParent));
	CHECK(infos.IsActive(infoChild));
	infos.SetActiveSelf(infoParent, false);
	CHECK(infos.IsActiveSelf(infoChild));                 // its own flag is untouched
	CHECK(!infos.IsActive(infoChild));                    // but the parent switched it off
	infos.SetActiveSelf(infoParent, true);
	CHECK(infos.IsActive(infoChild));

	// an entity without a row reads as active and unnamed, and the setters are no-ops
	Ecs::Entity infoNone = managers.CreateEntityWithTransform();
	CHECK(infos.IsActive(infoNone));
	CHECK(infos.GetName(infoNone).empty());
	infos.SetName(infoNone, "ignored");
	CHECK(infos.GetName(infoNone).empty());

	managers.DestroyEntity(infoEntity);
	CHECK(!infos.HasComponent(infoEntity));               // DestroyEntity released the row
	managers.DestroyEntity(infoParent);
	managers.DestroyEntity(infoChild);
	CHECK(!infos.HasComponent(infoParent));
	CHECK(!infos.HasComponent(infoChild));
	managers.DestroyEntity(infoNone);

	// ---- leaving a scene keeps the components, and the other scene's membership ----------
	sceneA.RemoveEntity(child);
	CHECK(!sceneA.HasEntity(child));
	CHECK(transforms.HasComponent(child));               // components untouched
	managers.GetRenderableManager().Destroy(child);         // ... but they can be destroyed explicitly
	CHECK(!renderables.HasComponent(child));
	sceneB.AddEntity(child);
	CHECK(sceneB.HasEntity(child));

	// ---- destroying an entity through the ManagerSet ------------------------------------------
	Ecs::Entity middle = managers.CreateEntityWithTransform();
	sceneA.AddEntity(middle);
	managers.GetLightManager().Create(middle, transforms);
	lights.GetLight(lights.GetInstance(middle)).intensity = 42.0f;
	managers.GetReflectionProbeManager().Create(middle);
	CHECK(probes.GetComponentCount() == 1);

	managers.DestroyEntity(middle);
	CHECK(!Ecs::IsAlive(middle));
	CHECK(!sceneA.HasEntity(middle));                    // HasEntity also checks liveness
	CHECK(sceneA.GetEntityCount() == 2);                 // still listed until Gc
	sceneA.Gc();
	CHECK(sceneA.GetEntityCount() == 1);                 // (e was removed later, child left A)
	CHECK(lights.GetComponentCount() == 1);              // only the child's light is left
	CHECK(probes.GetComponentCount() == 0);              // DestroyEntity released the probe row

	// ---- destroying a parent leaves the child alive and rebases it -----------------------
	ci = transforms.GetInstance(child);
	float const childWorldY = transforms.GetWorldPosition(ci).y;
	managers.DestroyEntity(e);
	sceneA.Gc();
	sceneB.Gc();
	CHECK(!Ecs::IsAlive(e));
	CHECK(sceneA.GetEntityCount() == 0);
	CHECK(sceneB.GetEntityCount() == 1);                 // the child, in B
	ci = transforms.GetInstance(child);
	CHECK(ci != 0);
	CHECK(transforms.GetParent(ci) == 0);                // root now
	CHECK(transforms.GetWorldPosition(ci).y == childWorldY);
	CHECK(lights.GetLight(lights.GetInstance(child)).transform->GetWorldPosition().y == childWorldY);

	// ---- clear ---------------------------------------------------------------------------
	sceneA.Clear();
	sceneB.Clear();
	CHECK(sceneA.GetEntityCount() == 0);
	CHECK(sceneB.GetEntityCount() == 0);
	CHECK(transforms.HasComponent(child));               // Clear() is membership only

	// ---- Gc on the manager set drops rows of entities destroyed behind its back ----------
	Ecs::Entity outside = managers.CreateEntityWithTransform();
	managers.GetRenderableManager().Create(outside);
	managers.GetReflectionProbeManager().Create(outside);
	infos.Create(outside, "Outside");
	Ecs::GetEntityManager().destroy(outside);            // the id dies without the managers knowing
	CHECK(!Ecs::IsAlive(outside));
	managers.Gc();
	CHECK(!transforms.HasComponent(outside));
	CHECK(!renderables.HasComponent(outside));
	CHECK(!probes.HasComponent(outside));
	CHECK(!infos.HasComponent(outside));

	std::printf("OK\n");
	std::fflush(stdout);
	std::_Exit(0);
}
