#pragma once

// The keys a feature's parameters live under in its data row (FeatureData::parameters).
//
// A document writes these names as attributes and reads them back, and the panels and the
// operations read and write the same names - so a typo in one place does not fail to compile,
// it silently leaves a default behind and the value is lost between a save and a reopen. Naming
// them once, here, is what makes the compiler catch that class of mistake.
//
// The names themselves must not change: they are what the files on disk already carry (see
// MoonDocument's writeParameters/readParameters), and renaming one would make every existing
// document lose that value.

namespace MOON
{
	namespace FeatureKeys
	{
		// ---- what the feature does to the shape below -------------------------------------
		/// 0 adds material, 1 takes it away. Every type that can cut has it.
		inline constexpr const char* kAddSubType = "addSubType";

		// ---- the pad (FeatureOpsExtrude.cpp) ----------------------------------------------
		inline constexpr const char* kLengthForward = "lengthForward";
		inline constexpr const char* kAngleForward = "angleForward";
		inline constexpr const char* kLengthRev = "lengthRev";
		inline constexpr const char* kAngleRev = "angleRev";
		/// 0 forward, 1 reversed, 2 both ways, 3 symmetric.
		inline constexpr const char* kDirType = "dirType";
		/// 0 length, 1 through all, 2 up to face.
		inline constexpr const char* kExtrudeType = "extrudeType";

		// ---- the transform features: mirror, circular and linear patterns ------------------
		/// Which mode a transform runs in (TransformMode: 0 feature, 1 whole shape).
		inline constexpr const char* kMode = "mode";
		/// The mirror's plane kind (FeatureOps.h: MirrorPlane*).
		inline constexpr const char* kPlaneType = "planeType";
		/// The circular pattern's axis kind (FeatureOps.h: PolarAxis*).
		inline constexpr const char* kAxisType = "axisType";
		inline constexpr const char* kOccurrences = "occurrences";
		inline constexpr const char* kAngle = "angle";
		inline constexpr const char* kReverse = "reverse";
		/// The linear pattern's first direction.
		inline constexpr const char* kDirectionType = "directionType";
		inline constexpr const char* kDimensionMode = "dimensionMode";
		inline constexpr const char* kLength = "length";
		// ...and the second one, under the "2" names the document writes.
		inline constexpr const char* kDirectionType2 = "directionType2";
		inline constexpr const char* kDimensionMode2 = "dimensionMode2";
		inline constexpr const char* kOccurrences2 = "occurrences2";
		inline constexpr const char* kLength2 = "length2";
		inline constexpr const char* kReverse2 = "reverse2";

		// ---- the revolve -----------------------------------------------------------------
		inline constexpr const char* kReverseAxis = "reverse";

		// ---- the pipe (FeatureOpsPipe.cpp) ------------------------------------------------
		inline constexpr const char* kTransition = "transition";
		inline constexpr const char* kBinormal = "binormal";

		// ---- the helix (FeatureOpsHelix.cpp) ----------------------------------------------
		inline constexpr const char* kAxisMode = "axisMode";
		inline constexpr const char* kPitch = "pitch";
		inline constexpr const char* kHeight = "height";
		inline constexpr const char* kTurns = "turns";
		inline constexpr const char* kGrowth = "growth";
		inline constexpr const char* kLeftHanded = "leftHanded";
		inline constexpr const char* kReversed = "reversed";
		/// Where the axis ended up when the feature was last built.
		inline constexpr const char* kAxisBase = "axisBase";
		inline constexpr const char* kAxisDir = "axisDir";

		// ---- the fillet and the chamfer ---------------------------------------------------
		inline constexpr const char* kRadius = "radius";
		inline constexpr const char* kSize = "size";
		inline constexpr const char* kOrigin1 = "origin1";
		inline constexpr const char* kDir1 = "dir1";
		inline constexpr const char* kOrigin2 = "origin2";
		inline constexpr const char* kDir2 = "dir2";

		// ---- the thickness, the loft and the datum line -----------------------------------
		inline constexpr const char* kThickness = "thickness";
		inline constexpr const char* kMidPoint = "midPoint";
		inline constexpr const char* kRuled = "ruled";
		inline constexpr const char* kClosed = "closed";
		inline constexpr const char* kOrigin = "origin";
		inline constexpr const char* kDirection = "direction";

		// ---- the datum plane (FeatureOpsDatumPlane.cpp) -----------------------------------
		inline constexpr const char* kMapMode = "mapMode";
		inline constexpr const char* kOffset = "offset";
		inline constexpr const char* kRotation = "rotation";
		inline constexpr const char* kAutomaticSize = "automaticSize";
		inline constexpr const char* kWidth = "width";
		inline constexpr const char* kNormal = "normal";
		inline constexpr const char* kXAxis = "xAxis";
	}
}
