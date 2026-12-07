#include "feature/DatumPlaneMode.h"

namespace MOON
{
	const std::vector<DatumPlaneMapMode>& DatumPlaneMapModes()
	{
		static const std::vector<DatumPlaneMapMode> modes = {
			DatumPlaneMapMode::Deactivated,
			DatumPlaneMapMode::ObjectXY,
			DatumPlaneMapMode::ObjectXZ,
			DatumPlaneMapMode::ObjectYZ,
			DatumPlaneMapMode::FlatFace,
			DatumPlaneMapMode::ThreePoints,
			DatumPlaneMapMode::NormalToEdge
		};
		return modes;
	}

	const char* DatumPlaneMapModeName(DatumPlaneMapMode p_mode)
	{
		switch (p_mode) {
		case DatumPlaneMapMode::Deactivated: return "Deactivated";
		case DatumPlaneMapMode::ObjectXY: return "ObjectXY";
		case DatumPlaneMapMode::ObjectXZ: return "ObjectXZ";
		case DatumPlaneMapMode::ObjectYZ: return "ObjectYZ";
		case DatumPlaneMapMode::FlatFace: return "FlatFace";
		case DatumPlaneMapMode::ThreePoints: return "ThreePointsPlane";
		case DatumPlaneMapMode::NormalToEdge: return "NormalToEdge";
		}
		return "Deactivated";
	}

	const char* DatumPlaneMapModeLabel(DatumPlaneMapMode p_mode)
	{
		switch (p_mode) {
		case DatumPlaneMapMode::Deactivated: return "Deactivated";
		case DatumPlaneMapMode::ObjectXY: return "Object XY";
		case DatumPlaneMapMode::ObjectXZ: return "Object XZ";
		case DatumPlaneMapMode::ObjectYZ: return "Object YZ";
		case DatumPlaneMapMode::FlatFace: return "Flat face";
		case DatumPlaneMapMode::ThreePoints: return "Three points";
		case DatumPlaneMapMode::NormalToEdge: return "Normal to edge";
		}
		return "Deactivated";
	}

	DatumPlaneMapMode DatumPlaneMapModeFromName(
		const std::string& p_name,
		DatumPlaneMapMode p_fallback)
	{
		for (DatumPlaneMapMode mode : DatumPlaneMapModes()) {
			if (p_name == DatumPlaneMapModeName(mode)) {
				return mode;
			}
		}
		return p_fallback;
	}

	int DatumPlaneRequiredReferenceCount(DatumPlaneMapMode p_mode)
	{
		switch (p_mode) {
		case DatumPlaneMapMode::Deactivated:
		case DatumPlaneMapMode::ObjectXY:
		case DatumPlaneMapMode::ObjectXZ:
		case DatumPlaneMapMode::ObjectYZ:
			return 0;
		case DatumPlaneMapMode::FlatFace:
			return 1;
		case DatumPlaneMapMode::NormalToEdge:
			// An edge for the direction, and a vertex saying where along it the
			// plane stands. The vertex is optional: without one the plane stands at
			// the start of the edge.
			return 2;
		case DatumPlaneMapMode::ThreePoints:
			return 3;
		}
		return 0;
	}
}
