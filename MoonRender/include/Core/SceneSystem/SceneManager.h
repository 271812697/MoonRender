#pragma once
#include "Core/SceneSystem/Scene.h"
namespace Core::SceneSystem
{
	/**
	* The scene manager of the current scene
	*/
	class SceneManager
	{
	public:

		/** 
		* Default constructor
		* @param p_managers where the components of the scenes' entities live (owned by the
		*        engine, see Ecs/ManagerSet.h)
		* @param p_sceneRootFolder (Optional)
		*/
		SceneManager(Ecs::ManagerSet& p_managers, const std::string& p_sceneRootFolder = "");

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
		Scene* GetCurrentScene() const;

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
		/// The component storage the scenes' entities live in. Not owned: the engine holds it.
		Ecs::ManagerSet& m_managers;
		std::unique_ptr<Scene> m_currentScene = nullptr;

		bool m_currentSceneLoadedFromPath = false;
		std::string m_currentSceneSourcePath = "";

		std::function<void()> m_delayedLoadCall;
	};
}