#include <tinyxml2.h>
#include <filesystem>

#include <Core/Engine.h>
#include <Core/SceneSystem/BvhService.h>
#include <Core/SceneSystem/SceneDefaults.h>
#include <Core/SceneSystem/SceneSerializer.h>
#include <Ecs/Scene.h>

#include "Core/SceneSystem/SceneManager.h"

Core::SceneSystem::SceneManager::SceneManager(Core::Engine& p_engine, const std::string& p_sceneRootFolder)
	: m_sceneRootFolder(p_sceneRootFolder)
	, m_engine(p_engine)
{
	LoadEmptyScene();
}

Core::SceneSystem::SceneManager::~SceneManager()
{
	UnloadCurrentScene();
}

void Core::SceneSystem::SceneManager::Update()
{
	if (m_delayedLoadCall)
	{
		m_delayedLoadCall();
		m_delayedLoadCall = 0;
	}
}

void Core::SceneSystem::SceneManager::LoadAndPlayDelayed(const std::string& p_path, bool p_absolute)
{
	m_delayedLoadCall = [this, p_path, p_absolute]
		{
			std::string previousSourcePath = GetCurrentSceneSourcePath();
			LoadScene(p_path, p_absolute);
			StoreCurrentSceneSourcePath(previousSourcePath);
			Play();
		};
}

void Core::SceneSystem::SceneManager::LoadEmptyScene()
{
	UnloadCurrentScene();
	m_currentScene = std::make_unique<Ecs::Scene>(m_engine.GetManagers());
	m_bvhService = std::make_unique<BvhService>(m_currentScene.get());
	m_isPlaying = false;
	SceneLoadEvent.Invoke();
}

void Core::SceneSystem::SceneManager::LoadDefaultScene()
{
	UnloadCurrentScene();
	m_currentScene = std::make_unique<Ecs::Scene>(m_engine.GetManagers());
	m_bvhService = std::make_unique<BvhService>(m_currentScene.get());
	m_isPlaying = false;

	AddDefaultLights(m_engine, *m_currentScene);

	//AddDefaultReflections(m_engine, *m_currentScene);
	//AddDefaultAtmosphere(m_engine, *m_currentScene);
	//AddDefaultSkysphere(m_engine, *m_currentScene);
	AddDefaultPostProcessStack(m_engine, *m_currentScene);
	SceneLoadEvent.Invoke();
}

bool Core::SceneSystem::SceneManager::LoadScene(const std::string& p_path, bool p_absolute)
{
	std::filesystem::path path =
		p_absolute ?
		std::filesystem::current_path() :
		std::filesystem::path{ m_sceneRootFolder };

	path /= p_path;

	tinyxml2::XMLDocument doc;
	doc.LoadFile(path.string().c_str());

	if (LoadSceneFromMemory(doc))
	{
		StoreCurrentSceneSourcePath(path.string());
		return true;
	}

	return false;
}

bool Core::SceneSystem::SceneManager::LoadSceneFromMemory(tinyxml2::XMLDocument& p_doc)
{
	if (!p_doc.Error())
	{
		tinyxml2::XMLNode* root = p_doc.FirstChild();
		if (root)
		{
			tinyxml2::XMLNode* sceneNode = root->FirstChildElement("scene");
			if (sceneNode)
			{
				LoadEmptyScene();
				SceneSerializer::Deserialize(m_engine, *m_currentScene, p_doc, sceneNode);
				return true;
			}
		}
	}

	return false;
}

void Core::SceneSystem::SceneManager::UnloadCurrentScene()
{
	if (m_currentScene)
	{
		// The engine destroys the rows and the ids; the scene's removed hook (registered on the
		// engine by the Moon side) releases the state the engine cannot know about.
		std::vector<Ecs::Entity> const entities = m_currentScene->GetEntities();
		for (Ecs::Entity const entity : entities)
		{
			m_engine.DestroyEntity(entity);
		}
		m_currentScene->Clear();
		m_bvhService.reset();
		m_currentScene.reset();
		m_isPlaying = false;
		SceneUnloadEvent.Invoke();
	}

	ForgetCurrentSceneSourcePath();
}

bool Core::SceneSystem::SceneManager::HasCurrentScene() const
{
	return m_currentScene != nullptr;
}

Ecs::Scene* Core::SceneSystem::SceneManager::GetCurrentScene() const
{
	return m_currentScene.get();
}

Core::SceneSystem::BvhService* Core::SceneSystem::SceneManager::GetBvhService() const
{
	return m_bvhService.get();
}

Core::Engine& Core::SceneSystem::SceneManager::GetEngine() const
{
	return m_engine;
}

void Core::SceneSystem::SceneManager::Play()
{
	m_isPlaying = true;
}

bool Core::SceneSystem::SceneManager::IsPlaying() const
{
	return m_isPlaying;
}

std::string Core::SceneSystem::SceneManager::GetCurrentSceneSourcePath() const
{
	return m_currentSceneSourcePath;
}

bool Core::SceneSystem::SceneManager::IsCurrentSceneLoadedFromDisk() const
{
	return m_currentSceneLoadedFromPath;
}

void Core::SceneSystem::SceneManager::StoreCurrentSceneSourcePath(const std::string& p_path)
{
	m_currentSceneSourcePath = p_path;
	m_currentSceneLoadedFromPath = true;
	CurrentSceneSourcePathChangedEvent.Invoke(m_currentSceneSourcePath);
}

void Core::SceneSystem::SceneManager::ForgetCurrentSceneSourcePath()
{
	m_currentSceneSourcePath = "";
	m_currentSceneLoadedFromPath = false;
	CurrentSceneSourcePathChangedEvent.Invoke(m_currentSceneSourcePath);
}
