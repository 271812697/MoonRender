#pragma once
#include <unordered_map>
#include <functional>
#include <memory>
#include <Tools/Eventing/Event.h>

#include "Core/ECS/Entity.h"
#include "Core/ECS/Components/CTransform.h"

#include <Ecs/EntityInfoManager.h>

#include "Core/API/ISerializable.h"

namespace Core::SceneSystem { class Scene; }

namespace Core::ECS
{
	class Actor : public API::ISerializable
	{
	public:
		Actor(int64_t p_actorID, const std::string& p_name, const std::string& p_tag, bool& p_playing);
		virtual ~Actor() override;

		/* Identity in the new ECS: an Actor owns an Entity id. Components will be looked up by
		 * that id in the scene's managers; this object only keeps the editor-side data. */
		ECS::Entity GetEntity() const;
		void SetScene(Core::SceneSystem::Scene& p_scene);
		/// Detaches every ECS-backed component (the transform row is destroyed and its data
		/// stays with the actor), used when the actor leaves a scene but survives.
		virtual void DetachFromScene();
		Core::SceneSystem::Scene* GetScene() const;

		const std::string& GetName() const;
		const std::string& GetTag() const;
		void SetName(const std::string& p_name);
		void SetTag(const std::string& p_tag);
		void SetActive(bool p_active);
		bool IsSelfActive() const;
		bool IsActive() const;
		void SetID(int64_t p_id);
		int64_t GetID() const;
		void SetParent(Actor& p_parent);
		void DetachFromParent();
		bool IsDescendantOf(const Actor* p_actor) const;
		bool HasParent() const;
		Actor* GetParent() const;
		Actor* GetChild(const std::string& p_name) const;
		int64_t GetParentID() const;
		/// The children, resolved from the TransformManager hierarchy (stage C of
		/// docs/FeatureRebuild.md: the actor no longer keeps its own list).
		std::vector<Actor*> GetChildren() const;
		void MarkAsDestroy();
		bool IsAlive() const;
		void SetSleeping(bool p_sleeping);
		void OnAwake();
		virtual void OnStart();
		void OnEnable();
		void OnDisable();
		void OnDestroy();
		virtual void OnUpdate(float p_deltaTime);
		void OnFixedUpdate(float p_deltaTime);
		void OnLateUpdate(float p_deltaTime);

		virtual void OnSerialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot) override;
		virtual void OnDeserialize(tinyxml2::XMLDocument& p_doc, tinyxml2::XMLNode* p_actorsRoot) override;

	private:
		Actor(const Actor& p_actor) = delete;
		void RecursiveSetActive(bool flag);
		void RecursiveActiveUpdate();
		void RecursiveWasActiveUpdate();
		/// Writes the entity's own active flag: the info manager's row while attached, the
		/// staging member while not.
		void SetActiveSelf(bool p_active);

	public:

		/* Some events that are triggered when an action occur on any actor */
		static Tools::Eventing::Event<Actor&>				DestroyedEvent;
		static Tools::Eventing::Event<Actor&>				CreatedEvent;
		static Tools::Eventing::Event<Actor&, Actor&>		AttachEvent;
		static Tools::Eventing::Event<Actor&>				DettachEvent;

	private:
		/* Settings. While the actor is in a scene these three live in the scene's
		 * Ecs::EntityInfoManager (name, tag, activeSelf) and these members are only the staging
		 * copy - the same shape the component handles use. */
		std::string		m_name;
		std::string		m_tag;
		bool			m_active = true;
		bool& m_playing;
		/// The info manager of the world this actor is attached to (null while detached).
		::Ecs::EntityInfoManager* m_entityInfo = nullptr;

		/* Internal settings */
		int64_t	m_actorID;

		/* ECS identity. The entity is allocated in the constructor and released in the
		 * destructor; m_scene is set by Scene when the actor is added to it. */
		ECS::Entity					m_entity;
		Core::SceneSystem::Scene*	m_scene = nullptr;

		bool	m_destroyed = false;
		bool	m_sleeping = true;
		bool	m_awaked = false;
		bool	m_started = false;
		bool	m_wasActive = false;

		/* Parenting. The hierarchy itself is the TransformManager rows (stage C of
		 * docs/FeatureRebuild.md); only the id stays here, because the scene files write it. */
		int64_t					m_parentID = 0;

	public:
		Components::CTransform transform;
	};
}

