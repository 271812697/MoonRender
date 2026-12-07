#pragma once

// The vocabulary of a pipe: how the profile is carried along the path, and what happens where
// two segments of the path meet - plus the names a document and a panel use for each.
//
// It used to be two enums inside the PipeFeature class. The class is on its way out (stage S5
// of docs/FeatureRebuild.md: the feature becomes data plus free functions), but the modes are
// still what a document stores and a panel lists, so they live here, on their own.
//
// The identifier - not the label - is what a document stores, and it matches FreeCAD's name
// for the same mode; an old file therefore reads the same way it always did.

#include <string>
#include <vector>

namespace MOON
{
	/** How the profile is carried along the path (FreeCAD's "Mode"). */
	enum class PipeMode
	{
		Standard,
		Fixed,
		Frenet,
		Binormal
	};

	/** What happens where two segments of the path meet (FreeCAD's "Transition"). */
	enum class PipeTransition
	{
		Transformed,
		RightCorner,
		RoundCorner
	};

	/// The modes, in the order a panel lists them.
	const std::vector<PipeMode>& PipeModes();

	/// The identifier a document stores ("Standard", "Frenet", ...).
	const char* PipeModeName(PipeMode p_mode);

	/// The text a panel shows ("Standard", "Frenet", ...).
	const char* PipeModeLabel(PipeMode p_mode);

	/// The mode an identifier names, or p_fallback when it names none.
	PipeMode PipeModeFromName(const std::string& p_name, PipeMode p_fallback);

	/// The transitions, in the order a panel lists them.
	const std::vector<PipeTransition>& PipeTransitions();

	/// The identifier a document stores ("Transformed", "RightCorner", ...).
	const char* PipeTransitionName(PipeTransition p_transition);

	/// The text a panel shows ("Transformed", "Right corner", ...).
	const char* PipeTransitionLabel(PipeTransition p_transition);

	/// The transition an identifier names, or p_fallback when it names none.
	PipeTransition PipeTransitionFromName(
		const std::string& p_name,
		PipeTransition p_fallback);
}
