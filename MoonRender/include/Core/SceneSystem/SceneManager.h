#pragma once
#include <Ecs/Scene.h>
#include <Tools/Eventing/Event.h>

#include <functional>
#include <memory>
#include <string>

namespace Core { class Engine; }
namespace tinyxml2 { class XMLDocument; }

namespace Core::SceneSystem
{
	class BvhService;

	/**
	* The scene manager of the current scene
	*/
	class SceneManager
	{
	public:

		/**
		* Default constructor
		* @param p_engine the engine that owns the managers and creates/destroys entities
		* @param p_sceneRootFolder (Optional)
		*/
		SceneManager(Core::Engine& p_engine, const std::string& p_sceneRootFolder = "");

		/**
		* Default destructor
		*/
		~SceneManager();

		/**
		* Update
		*/
		void Update();

		/**
		* Load an play a scene with a delay
		* @param p_path
		* @param p_absolute
		*/
		void LoadAndPlayDelayed(const std::string& p_path, bool p_absolute = false);

		/**
		* Load an empty scene in memory
		*/
		void LoadEmptyScene();

		/**
		* Load a default scene in memory
		*/
		void LoadDefaultScene();

		/**
		* Load specific scene in memory
		* @param p_scenePath
		* @param p_absolute (If this setting is set to true, the scene loader will ignore the "SceneRootFolder" given on SceneManager construction)
		*/
		bool LoadScene(const std::string& p_path, bool p_absolute = false);

		/**
		* Load specific scene in memory
		* @param p_scenePath
		*/
		bool LoadSceneFromMemory(tinyxml2::XMLDocument& p_doc);

		/**
		* Destroy current scene from memory
		*/
		void UnloadCurrentScene();

		/**
		* Return true if a scene is currently loaded
		*/
		bool HasCurrentScene() const;

		/*
		* Return current loaded scene
		*/
		Ecs::Scene* GetCurrentScene() const;

		/** The scene query service of the current scene. Null when no scene is loaded. */
		BvhService* GetBvhService() const;

		/** The engine the scene's entities are managed by. */
		Core::Engine& GetEngine() const;

		/** Current scene runtime state (the old Scene::Play/IsPlaying). */
		void Play();
		bool IsPlaying() const;

		/**
		* Return the current scene source path
		*/
		std::string GetCurrentSceneSourcePath() const;

		/**
		* Return true if the currently loaded scene has been loaded from a file
		*/
		bool IsCurrentSceneLoadedFromDisk() const;

		/**
		* Store the given path as the current scene source path
		* @param p_path
		*/
		void StoreCurrentSceneSourcePath(const std::string& p_path);

		/**
		* Reset the current scene source path to an empty string
		*/
		void ForgetCurrentSceneSourcePath();

	public:
		Tools::Eventing::Event<> SceneLoadEvent;
		Tools::Eventing::Event<> SceneUnloadEvent;
		Tools::Eventing::Event<const std::string&> CurrentSceneSourcePathChangedEvent;

	private:
		const std::string m_sceneRootFolder;
		/// The engine that owns the component storage and creates/destroys the entities. Not
		/// owned: the editor's Context holds it.
		Core::Engine& m_engine;
		std::unique_ptr<Ecs::Scene> m_currentScene = nullptr;
		/// The current scene's BVH/ray-query service. It is a scene service, not part of the
		/// entity set itself.
		std::unique_ptr<BvhService> m_bvhService = nullptr;

		bool m_currentSceneLoadedFromPath = false;
		bool m_isPlaying = false;
		std::string m_currentSceneSourcePath = "";

		std::function<void()> m_delayedLoadCall;
	};
}
