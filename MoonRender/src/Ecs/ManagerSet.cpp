#include "Ecs/ManagerSet.h"

namespace Ecs
{
	ManagerSet::ManagerSet(utils::EntityManager& p_entityManager)
		: m_entityManager(p_entityManager)
		, m_entityInfoManager(m_transformManager)
	{
	}

	ManagerSet::~ManagerSet() = default;

	Entity ManagerSet::CreateEntity()
	{
		return m_entityManager.create();
	}

	Entity ManagerSet::CreateEntityWithTransform()
	{
		Entity const e = m_entityManager.create();
		m_transformManager.Create(e);
		return e;
	}

	void ManagerSet::DestroyEntity(Entity e)
	{
		if (!IsAlive(e))
		{
			return;
		}

		// payloads first (their TransformRefs read the transform row), then the simple rows
		m_lightManager.Destroy(e);
		m_cameraManager.Destroy(e);
		m_renderableManager.Destroy(e);
		m_materialManager.Destroy(e);
		m_postProcessManager.Destroy(e);
		m_reflectionProbeManager.Destroy(e);
		m_entityInfoManager.Destroy(e);
		m_transformManager.Destroy(e);

		m_entityManager.destroy(e);
	}

	void ManagerSet::Gc()
	{
		m_transformManager.Gc(m_entityManager);
		m_renderableManager.Gc(m_entityManager);
		m_lightManager.Gc(m_entityManager);
		m_cameraManager.Gc(m_entityManager);
		m_materialManager.Gc(m_entityManager);
		m_postProcessManager.Gc(m_entityManager);
		m_reflectionProbeManager.Gc(m_entityManager);
		m_entityInfoManager.Gc(m_entityManager);
	}
}
