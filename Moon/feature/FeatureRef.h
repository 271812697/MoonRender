#pragma once
#include "core/geometry/GeometryHandles.h"

#include <cstddef>

namespace MOON
{
	class Feature;

	/** Editor-side reference to a backend-owned Feature.
	 *
	 * It carries only the FeatureHandle; the model object lives in FeatureStore. FeatureOps
	 * accessors take FeatureRef so a call site can pass a handle held by a panel, tree or
	 * document (or an existing Feature& converted to its handle). It has no pointer or
	 * reference conversions back to the backend model: no editor code resolves a Feature* from
	 * the handle any more. */
	struct FeatureRef
	{
		Geometry::FeatureHandle handle{};

		FeatureRef() noexcept = default;
		FeatureRef(Feature const& p_feature) noexcept;
		FeatureRef(Feature const* p_feature) noexcept;
		FeatureRef(std::nullptr_t) noexcept {}
		explicit FeatureRef(Geometry::FeatureHandle p_handle) noexcept : handle(p_handle) {}

		Geometry::FeatureHandle GetHandle() const noexcept { return handle; }
		Geometry::FeatureHandle GetGeometryHandle() const noexcept { return handle; }
		explicit operator bool() const noexcept { return static_cast<bool>(handle); }

		FeatureRef& operator=(std::nullptr_t) noexcept
		{
			handle = {};
			return *this;
		}
		bool operator==(FeatureRef const& p_other) const noexcept { return handle == p_other.handle; }
		bool operator!=(FeatureRef const& p_other) const noexcept { return handle != p_other.handle; }
		bool operator==(std::nullptr_t) const noexcept { return !handle; }
		bool operator!=(std::nullptr_t) const noexcept { return static_cast<bool>(handle); }
	};
}
