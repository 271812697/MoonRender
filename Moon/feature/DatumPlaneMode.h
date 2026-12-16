#pragma once

// The vocabulary of a datum plane: how it finds its place, and the names a document and a
// panel use for each mode.
//
// DatumPlaneFeature carries its own MapMode; these helpers are the vocabulary the task panel
// and the document use, and FeatureOps converts between the two. They were moved out of the
// class during the feature-data experiment and are kept here so those call sites stay put.
//
// The identifier - not the label - is what a document stores, and it matches FreeCAD's name
// for the same mode; an old file therefore reads the same way it always did.

#include <string>
#include <vector>

namespace MOON
{
	/// How a datum plane finds its place.
	enum class DatumPlaneMapMode
	{
		Deactivated,
		ObjectXY,
		ObjectXZ,
		ObjectYZ,
		FlatFace,
		ThreePoints,
		NormalToEdge
	};

	/// The modes, in the order a panel lists them.
	const std::vector<DatumPlaneMapMode>& DatumPlaneMapModes();

	/// The identifier a document stores ("FlatFace", "ObjectXY", ...).
	const char* DatumPlaneMapModeName(DatumPlaneMapMode p_mode);

	/// The text a panel shows ("Flat face", "Object XY", ...).
	const char* DatumPlaneMapModeLabel(DatumPlaneMapMode p_mode);

	/// The mode an identifier names, or p_fallback when it names none.
	DatumPlaneMapMode DatumPlaneMapModeFromName(
		const std::string& p_name,
		DatumPlaneMapMode p_fallback = DatumPlaneMapMode::ObjectXY);

	/// How many sub-shapes the mode works on: none, one, or three points.
	int DatumPlaneRequiredReferenceCount(DatumPlaneMapMode p_mode);
}
