#pragma once
#include "core/geometry/GeometryHandles.h"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

namespace MOON
{
	class Feature;
}

namespace MOON::Geometry
{
	/** Owns the Feature model objects on the geometry backend.
	 *
	 * Features are created and destroyed by the backend through CreateFeature/DestroyFeature
	 * commands; the editor side holds only FeatureHandle values and talks to the store through
	 * commands or the immutable type metadata. Find() is for the geometry backend's command
	 * bodies and inline execution; it is a borrow, not an ownership path:
	 * a released handle resolves to null. */
	class FeatureStore final
	{
	public:
		FeatureStore();
		~FeatureStore();
		FeatureStore(const FeatureStore&) = delete;
		FeatureStore& operator=(const FeatureStore&) = delete;

		/** Takes ownership of p_feature, allocates a handle, writes the handle on the feature and
		 * returns it. A null feature returns an empty handle. */
		FeatureHandle Create(std::unique_ptr<Feature> p_feature);
		/** Destroys the feature and invalidates its handle. Returns false for an unknown handle. */
		bool Destroy(FeatureHandle p_handle);
		/** Borrowed lookup for backend command execution and inline paths. The object stays
		 * owned by the store; callers must not outlive Destroy(). */
		Feature* Find(FeatureHandle p_handle) const;
		/** Immutable type name ("ExtrudeFeature", ...) recorded when the feature was created.
		 * Safe to query from the editor thread; empty for an unknown handle. */
		std::string TypeOf(FeatureHandle p_handle) const;
		/** Whether the feature is a Feature3D (a solid-producing step, directly or through a
		 * subclass), recorded at creation. Safe from the editor thread. */
		bool Is3D(FeatureHandle p_handle) const;
		/** Destroys every remaining feature. Used when the service tears down with no document
		 * left to own them. */
		void Clear();
		size_t Size() const;

	private:
		mutable std::mutex m_lock;
		std::unordered_map<uint64_t, std::unique_ptr<Feature>> m_features;
		std::unordered_map<uint64_t, std::string> m_types;
		std::unordered_map<uint64_t, bool> m_is3D;
		uint64_t m_next = 1;
	};
}
