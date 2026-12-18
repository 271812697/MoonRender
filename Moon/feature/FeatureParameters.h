#pragma once
#include "feature/FeatureSnapshot.h"

#include <Maths/FVector3.h>

#include <cstdint>
#include <vector>

namespace MOON
{
	class Feature;
}

namespace MOON::FeatureParameters
{
	/** Backend-owned feature parameter accessors used by the GetFeature / SetFeature commands.
	 * The property list mirrors the scalar/vector accessors in FeatureOps.h; each id names one
	 * free-model field pair so the command payload stays (feature handle, property id, value).
	 * The apply/up-to-face operations and the shape/pose/name/sketch helpers still use the
	 * FeatureOps bridge. */
	enum class FeaturePropertyId : uint32_t
	{
		DatumPlaneMapMode,
		DatumPlaneOffset,
		DatumPlaneRotation,
		DatumPlaneAutomaticSize,
		DatumPlaneLength,
		DatumPlaneWidth,
		DatumPlaneOrigin,
		DatumPlaneNormal,
		DatumPlaneXAxis,
		FilletRadius,
		FilletLen,
		FilletUseAllEdges,
		FilletToolSubtractive,
		FilletOrigin1,
		FilletDir1,
		FilletOrigin2,
		FilletDir2,
		ChamferType,
		ChamferSize,
		ChamferSize2,
		ChamferAngle,
		ChamferLen,
		ChamferFlipDirection,
		ChamferUseAllEdges,
		ChamferToolSubtractive,
		ChamferOrigin1,
		ChamferDir1,
		ChamferOrigin2,
		ChamferDir2,
		PolarMode,
		PolarAxisType,
		PolarOccurrences,
		PolarAngle,
		PolarReverse,
		LinearMode,
		LinearDirectionType,
		LinearDimensionMode,
		LinearOccurrences,
		LinearLength,
		LinearReverse,
		LinearDirectionType2,
		LinearDimensionMode2,
		LinearOccurrences2,
		LinearLength2,
		LinearReverse2,
		ExtrudeLengthForward,
		ExtrudeAngleForward,
		ExtrudeLengthRev,
		ExtrudeAngleRev,
		ExtrudeDirType,
		ExtrudeType,
		ExtrudeAddSubType,
		HelixAddSubType,
		HelixMode,
		HelixAxisMode,
		HelixPitch,
		HelixHeight,
		HelixTurns,
		HelixAngle,
		HelixGrowth,
		HelixLeftHanded,
		HelixReversed,
		HelixAxisBase,
		HelixAxisDirection,
		PipeAddSubType,
		PipeMode,
		PipeTransition,
		PipeBinormal,
		MirrorMode,
		MirrorPlaneType,
		RevolveAngle,
		RevolveAddSubType,
		RevolveAxisType,
		RevolveReverse,
		RevolveOrigin,
		// Datum line.
		DatumLineOrigin,
		DatumLineDirection,
		DatumLineLength,
		// Thickness.
		ThicknessValue,
		ThicknessScale,
		ThicknessMode,
		ThicknessJoinType,
		ThicknessReverse,
		ThicknessIntersection,
		ThicknessDir,
		ThicknessMidPoint,
		// Loft.
		LoftAddSubType,
		LoftRuled,
		LoftClosed,
		// Geometry-typed parameters (gp_Vec / gp_Ax1 / gp_Ax2).
		ExtrudeDirection,
		LinearDirection,
		LinearDirection2,
		RevolveAxis,
		PolarAxis,
		MirrorPlane,
		// Links between features.
		HelixAxisFeature,
		PipeSpine,
		ExtrudeUpToFaceFeature,
		Profile,
		Originals,
		Sections,
		BaseFeature,
		// Text fields (name/tag/identity, source path, the up-to-face reference).
		Name,
		Tag,
		FeatureSourcePath,
		ExtrudeUpToFaceReference,
		// String-list fields.
		ExtrudeUpToFaceNames,
		// Computed predicates (read-only properties).
		ToolSubtractive,
	};

	bool GetFloat(Feature const& p_feature, uint32_t p_property, float& p_out);
	bool SetFloat(Feature& p_feature, uint32_t p_property, float p_value);
	bool GetDouble(Feature const& p_feature, uint32_t p_property, double& p_out);
	bool SetDouble(Feature& p_feature, uint32_t p_property, double p_value);
	bool GetInt(Feature const& p_feature, uint32_t p_property, int& p_out);
	bool SetInt(Feature& p_feature, uint32_t p_property, int p_value);
	bool GetBool(Feature const& p_feature, uint32_t p_property, bool& p_out);
	bool SetBool(Feature& p_feature, uint32_t p_property, bool p_value);
	bool GetVector(
		Feature const& p_feature, uint32_t p_property, Maths::FVector3& p_out);
	bool SetVector(
		Feature& p_feature, uint32_t p_property, const Maths::FVector3& p_value);
	bool GetVec(
		Feature const& p_feature, uint32_t p_property, Maths::FVector3& p_direction);
	bool SetVec(
		Feature& p_feature, uint32_t p_property, const Maths::FVector3& p_direction);
	bool GetAxis(
		Feature const& p_feature,
		uint32_t p_property,
		Maths::FVector3& p_origin,
		Maths::FVector3& p_direction);
	bool SetAxis(
		Feature& p_feature,
		uint32_t p_property,
		const Maths::FVector3& p_origin,
		const Maths::FVector3& p_direction);
	bool GetPlane(
		Feature const& p_feature,
		uint32_t p_property,
		Maths::FVector3& p_origin,
		Maths::FVector3& p_normal);
	bool SetPlane(
		Feature& p_feature,
		uint32_t p_property,
		const Maths::FVector3& p_origin,
		const Maths::FVector3& p_normal);
	bool GetLink(Feature& p_feature, uint32_t p_property, Feature*& p_linked);
	bool SetLink(Feature& p_feature, uint32_t p_property, Feature* p_linked);
	bool GetLinks(
		Feature& p_feature, uint32_t p_property, std::vector<Feature*>& p_linked);
	bool SetLinks(
		Feature& p_feature,
		uint32_t p_property,
		const std::vector<Feature*>& p_linked);
	bool GetSubValues(Feature const& p_feature, std::vector<std::string>& p_values);
	bool SetSubValues(Feature& p_feature, const std::vector<std::string>& p_values);
	bool GetReferenceNames(
		Feature const& p_feature, std::vector<std::vector<std::string>>& p_names);
	bool SetReferenceNames(
		Feature& p_feature, const std::vector<std::vector<std::string>>& p_names);
	bool GetText(Feature const& p_feature, uint32_t p_property, std::string& p_out);
	bool SetText(Feature& p_feature, uint32_t p_property, const std::string& p_value);
	bool GetStrings(
		Feature const& p_feature, uint32_t p_property, std::vector<std::string>& p_out);
	bool SetStrings(
		Feature& p_feature,
		uint32_t p_property,
		const std::vector<std::string>& p_value);
	/** Copies every parameter and base field of the backend-owned feature into one flat
	 * snapshot. Called on the geometry thread after a command changed the model. */
	FeatureSnapshot CaptureSnapshot(Feature& p_feature);
}
