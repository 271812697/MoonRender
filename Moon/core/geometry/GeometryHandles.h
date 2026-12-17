#pragma once
#include <cstdint>

namespace MOON::Geometry
{
	/** A generational handle value: copied across commands, never dereferenced.
	 * Handles are allocated monotonically; releasing one invalidates it for good (no slot reuse
	 * in this first version), so a stale handle fails to resolve instead of naming a new object. */
	template <typename Tag>
	struct TypedHandle
	{
		uint64_t value = 0;

		constexpr TypedHandle() noexcept = default;
		explicit constexpr TypedHandle(uint64_t p_value) noexcept : value(p_value) {}

		explicit constexpr operator bool() const noexcept { return value != 0; }
		constexpr bool operator==(TypedHandle const& p_other) const noexcept { return value == p_other.value; }
		constexpr bool operator!=(TypedHandle const& p_other) const noexcept { return value != p_other.value; }
		constexpr bool operator<(TypedHandle const& p_other) const noexcept { return value < p_other.value; }
	};

	struct FeatureTag {};
	struct SketchTag {};
	struct ResultTag {};

	using FeatureHandle = TypedHandle<FeatureTag>;
	using SketchHandle = TypedHandle<SketchTag>;
	using GeometryResultHandle = TypedHandle<ResultTag>;
}
