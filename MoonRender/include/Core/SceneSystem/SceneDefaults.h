#pragma once

namespace Core { class Engine; }
namespace Ecs { class Scene; }

namespace Core::SceneSystem
{
	/// The default scene contents (camera, light rig, post-process stack, sky sphere, atmosphere).
	/// They are helpers over the Engine (which creates the entities) and the Ecs::Scene (which
	/// lists them); they are not part of the scene class.
	void AddDefaultCamera(Core::Engine& p_engine, Ecs::Scene& p_scene);
	void AddDefaultLights(Core::Engine& p_engine, Ecs::Scene& p_scene);
	void AddDefaultReflections(Core::Engine& p_engine, Ecs::Scene& p_scene);
	void AddDefaultPostProcessStack(Core::Engine& p_engine, Ecs::Scene& p_scene);
	void AddDefaultSkysphere(Core::Engine& p_engine, Ecs::Scene& p_scene);
	void AddDefaultAtmosphere(Core::Engine& p_engine, Ecs::Scene& p_scene);
}
