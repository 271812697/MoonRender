#include "core/geometry/FeatureStore.h"

#include "feature/Feature.h"
#include "feature/FeatureType.h"

namespace MOON::Geometry
{
	FeatureStore::FeatureStore() = default;

	FeatureStore::~FeatureStore()
	{
		Clear();
	}

	FeatureHandle FeatureStore::Create(std::unique_ptr<Feature> p_feature)
	{
		if (!p_feature)
		{
			return {};
		}
		std::lock_guard lock(m_lock);
		const FeatureHandle handle{ m_next++ };
		p_feature->m_geometryHandle = handle;
		if (const char* const type = FeatureTypeOf(p_feature.get()))
		{
			m_types.emplace(handle.value, type);
		}
		m_is3D.emplace(handle.value, dynamic_cast<Feature3D*>(p_feature.get()) != nullptr);
		m_features.emplace(handle.value, std::move(p_feature));
		return handle;
	}

	bool FeatureStore::Destroy(FeatureHandle p_handle)
	{
		std::unique_ptr<Feature> victim;
		{
			std::lock_guard lock(m_lock);
			auto it = m_features.find(p_handle.value);
			if (it == m_features.end())
			{
				return false;
			}
			victim = std::move(it->second);
			m_features.erase(it);
			m_types.erase(p_handle.value);
			m_is3D.erase(p_handle.value);
		}
		// The destructor runs outside the store lock: a Feature destructor may release its
		// sketch (which unbinds a sketch handle) or notify helpers that take their own locks.
		victim.reset();
		return true;
	}

	Feature* FeatureStore::Find(FeatureHandle p_handle) const
	{
		if (!p_handle)
		{
			return nullptr;
		}
		std::lock_guard lock(m_lock);
		const auto it = m_features.find(p_handle.value);
		return it != m_features.end() ? it->second.get() : nullptr;
	}

	std::string FeatureStore::TypeOf(FeatureHandle p_handle) const
	{
		if (!p_handle)
		{
			return {};
		}
		std::lock_guard lock(m_lock);
		const auto it = m_types.find(p_handle.value);
		return it != m_types.end() ? it->second : std::string{};
	}

	bool FeatureStore::Is3D(FeatureHandle p_handle) const
	{
		if (!p_handle)
		{
			return false;
		}
		std::lock_guard lock(m_lock);
		const auto it = m_is3D.find(p_handle.value);
		return it != m_is3D.end() && it->second;
	}


	void FeatureStore::Clear()
	{
		std::unordered_map<uint64_t, std::unique_ptr<Feature>> victims;
		std::unordered_map<uint64_t, std::string> types;
		{
			std::lock_guard lock(m_lock);
			victims.swap(m_features);
			types.swap(m_types);
			m_is3D.clear();
		}
		victims.clear();
	}

	size_t FeatureStore::Size() const
	{
		std::lock_guard lock(m_lock);
		return m_features.size();
	}
}
