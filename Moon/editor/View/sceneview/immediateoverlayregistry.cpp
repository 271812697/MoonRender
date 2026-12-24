#include "editor/View/sceneview/immediateoverlayregistry.h"

#include <utility>

namespace MOON
{
	ImmediateOverlayRegistry& ImmediateOverlayRegistry::Instance()
	{
		static ImmediateOverlayRegistry instance;
		return instance;
	}

	int ImmediateOverlayRegistry::Add(Callback p_callback)
	{
		if (!p_callback) {
			return 0;
		}
		std::lock_guard<std::mutex> lock(m_mutex);
		const int id = m_nextId++;
		m_entries.push_back({ id, std::move(p_callback) });
		return id;
	}

	void ImmediateOverlayRegistry::Remove(int p_id)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		for (auto it = m_entries.begin(); it != m_entries.end(); ++it) {
			if (it->id == p_id) {
				m_entries.erase(it);
				return;
			}
		}
	}

	void ImmediateOverlayRegistry::DrawAll()
	{
		std::vector<Callback> callbacks;
		{
			std::lock_guard<std::mutex> lock(m_mutex);
			callbacks.reserve(m_entries.size());
			for (const Entry& entry : m_entries) {
				if (entry.callback) {
					callbacks.push_back(entry.callback);
				}
			}
		}
		for (const Callback& callback : callbacks) {
			callback();
		}
	}
}
