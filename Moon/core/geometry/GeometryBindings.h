#pragma once
#include "core/geometry/GeometryHandles.h"

#include <mutex>
#include <unordered_map>

namespace MOON
{
	class Feature;
	class SketcherObj;
}

namespace MOON::Geometry
{
	/** Maps frontend geometry handles to the frontend objects the geometry backend has to
	 * compute for.
	 *
	 * Phase-1 boundary: the Feature/Sketcher model is still owned by the editor thread; the
	 * geometry backend borrows it through this handle table for foreground operations only.
	 * Background commands (tessellation) capture shape handles and never use this table.
	 * Unbinding invalidates the handle, so a command queued with a released handle fails to
	 * resolve instead of touching a destroyed object. */
	class GeometryBindings
	{
	public:
		FeatureHandle BindFeature(Feature& p_feature);
		SketchHandle BindSketch(SketcherObj& p_sketch);
		void UnbindFeature(FeatureHandle p_handle);
		void UnbindSketch(SketchHandle p_handle);

		Feature* Find(FeatureHandle p_handle) const;
		SketcherObj* Find(SketchHandle p_handle) const;

		void Clear();

	private:
		mutable std::mutex m_lock;
		std::unordered_map<uint64_t, Feature*> m_features;
		std::unordered_map<uint64_t, SketcherObj*> m_sketches;
		uint64_t m_next = 1;
	};
}
