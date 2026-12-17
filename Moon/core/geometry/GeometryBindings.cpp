#include "core/geometry/GeometryBindings.h"

#include "feature/Feature.h"
#include "Sketcher/SketcherObj.h"

namespace MOON::Geometry
{
	FeatureHandle GeometryBindings::BindFeature(Feature& p_feature)
	{
		std::lock_guard lock(m_lock);
		const uint64_t id = m_next++;
		m_features.emplace(id, &p_feature);
		return FeatureHandle{ id };
	}

	SketchHandle GeometryBindings::BindSketch(SketcherObj& p_sketch)
	{
		std::lock_guard lock(m_lock);
		const uint64_t id = m_next++;
		m_sketches.emplace(id, &p_sketch);
		return SketchHandle{ id };
	}

	void GeometryBindings::UnbindFeature(FeatureHandle p_handle)
	{
		std::lock_guard lock(m_lock);
		m_features.erase(p_handle.value);
	}

	void GeometryBindings::UnbindSketch(SketchHandle p_handle)
	{
		std::lock_guard lock(m_lock);
		m_sketches.erase(p_handle.value);
	}

	Feature* GeometryBindings::Find(FeatureHandle p_handle) const
	{
		std::lock_guard lock(m_lock);
		const auto it = m_features.find(p_handle.value);
		return it != m_features.end() ? it->second : nullptr;
	}

	SketcherObj* GeometryBindings::Find(SketchHandle p_handle) const
	{
		std::lock_guard lock(m_lock);
		const auto it = m_sketches.find(p_handle.value);
		return it != m_sketches.end() ? it->second : nullptr;
	}

	void GeometryBindings::Clear()
	{
		std::lock_guard lock(m_lock);
		m_features.clear();
		m_sketches.clear();
	}
}
