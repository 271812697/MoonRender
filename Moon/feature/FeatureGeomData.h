#pragma once

// The geometry a feature carries that is neither a parameter nor a link.
//
// docs/FeatureRebuild.md splits a feature's data three ways: parameters (float precision, in
// FeatureData::parameters), links (entities, in FeatureLinkData.h), and this - a pose or a
// direction kept at double precision, because the kernel works in doubles and a float vector
// would round the axis of a revolve or the plane of a mirror.
//
// It is here rather than on the feature classes because those are on their way out (stage S5):
// a feature that is only its data still needs somewhere to keep a gp_Ax1. Each type gets its
// own small row - a feature only has the one it can use - and FeatureOps reads and writes them
// (see the *Axis / *Plane / *Direction functions there).

#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Vec.hxx>

namespace MOON
{
	/** The direction a pad is extruded in (ExtrudeFeature::finalDir).
	 *
	 * gp_Vec rather than a row vector: the prism is built along it and the panel's arrow is
	 * placed from it, so the two have to agree to the last bit. A linear pattern uses both
	 * slots (it repeats along two directions); a pad only the first. */
	struct DirectionData
	{
		gp_Vec direction{ 0.0, 0.0, 1.0 };
		gp_Vec direction2{ 0.0, 1.0, 0.0 };
	};

	/// The axis a revolve sweeps around, or a circular pattern turns about.
	struct AxisData
	{
		gp_Ax1 axis{};
	};

	/// The plane a mirror reflects across.
	struct PlaneData
	{
		gp_Ax2 plane{};
	};
}
