#pragma once

// The vocabulary of a helix: which three of its five parameters are given, and which line it
// winds around - plus the names a document and a panel use for each.
//
// It used to be two enums inside the HelixFeature class. The class is on its way out (stage S5
// of docs/FeatureRebuild.md: a feature becomes data plus free functions), but these choices are
// still what a document stores and a panel lists, so they live here, on their own.
//
// The identifier - not the label - is what a document stores; the mode names are the ones
// FreeCAD's helix mode enum carries, so an old file reads the same way it always did.

#include <string>
#include <vector>

namespace MOON
{
	/** Which three of the five parameters are given; the rest are worked out. The names are
	 * FreeCAD's, and they are what a document stores. */
	enum class HelixMode
	{
		PitchHeightAngle,
		PitchTurnsAngle,
		HeightTurnsAngle,
		HeightTurnsGrowth
	};

	/** Which line the helix winds around. The first three are the sketch's own axes, through
	 * the origin of the sketch - FreeCAD's "Normal / Vertical / Horizontal sketch axis", the
	 * choices its helix panel offers next to a picked line. */
	enum class HelixAxisMode
	{
		Normal,     ///< the sketch's normal (out of its plane)
		Vertical,   ///< the sketch's vertical axis, lying in its plane
		Horizontal, ///< the sketch's horizontal axis, lying in its plane
		Reference   ///< a line that was picked: a datum line, or an edge of the body
	};

	/// The modes, in the order a panel lists them.
	const std::vector<HelixMode>& HelixModes();

	/// The identifier a document stores ("pitch_height_angle", ...).
	const char* HelixModeName(HelixMode p_mode);

	/// The text a panel shows ("Pitch, height, angle", ...).
	const char* HelixModeLabel(HelixMode p_mode);

	/// The mode an identifier names, or p_fallback when it names none.
	HelixMode HelixModeFromName(const std::string& p_name, HelixMode p_fallback);

	/// The axis modes, in the order a panel lists them.
	const std::vector<HelixAxisMode>& HelixAxisModes();

	/// The identifier a document stores ("Normal", "Vertical", ...).
	const char* HelixAxisModeName(HelixAxisMode p_mode);

	/// The text a panel shows ("Vertical sketch axis", ...).
	const char* HelixAxisModeLabel(HelixAxisMode p_mode);

	/// The axis mode an identifier names, or p_fallback when it names none.
	HelixAxisMode HelixAxisModeFromName(
		const std::string& p_name,
		HelixAxisMode p_fallback);
}
