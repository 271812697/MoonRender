#pragma once

#include <functional>
#include <mutex>
#include <vector>

namespace MOON
{
	/** Per-frame callbacks for temporary 3D overlays drawn with ImRenderer after its frame
	 * begins. The registry is view-agnostic and holds no scene/business state; owners
	 * add a callback and remove it when their overlay ends. */
	class ImmediateOverlayRegistry
	{
	public:
		using Callback = std::function<void()>;

		static ImmediateOverlayRegistry& Instance();

		int Add(Callback p_callback);
		void Remove(int p_id);
		void DrawAll();

	private:
		struct Entry
		{
			int id = 0;
			Callback callback;
		};

		std::vector<Entry> m_entries;
		int m_nextId = 1;
		std::mutex m_mutex;
	};
}
