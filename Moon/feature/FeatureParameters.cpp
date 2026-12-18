#include "feature/FeatureParameters.h"

// The parameter accessor tables are generated from the pure-model accessors in FeatureOps.cpp.
// They run on the geometry backend against Feature objects owned by FeatureStore; the frontend
// FeatureOps accessors record the matching GetFeature*/SetFeature* command and wait for it.

#include "TopoShape.h"

#include "feature/ChamferFeature.h"
#include "feature/DatumLineFeature.h"
#include "feature/DatumPlaneFeature.h"
#include "feature/ExtrudeFeature.h"
#include "feature/Feature.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/FeatureOps.h"
#include "feature/FilletFeature.h"
#include "feature/HelixFeature.h"
#include "feature/LinearPatternFeature.h"
#include "feature/LoftFeature.h"
#include "feature/MirrorFeature.h"
#include "feature/PipeFeature.h"
#include "feature/PolarPatternFeature.h"
#include "feature/RevolveFeature.h"
#include "feature/SketcherFeature.h"
#include "feature/ThicknessFeature.h"
#include "feature/TransformMode.h"

namespace MOON::FeatureParameters
{
	namespace
	{
		void SetVector(float (&p_values)[3], float p_x, float p_y, float p_z)
		{
			p_values[0] = p_x;
			p_values[1] = p_y;
			p_values[2] = p_z;
		}

		void ClearVector(float (&p_values)[3])
		{
			SetVector(p_values, 0.0f, 0.0f, 0.0f);
		}

		Maths::FVector3 VectorFrom(float const (&p_values)[3])
		{
			return Maths::FVector3(p_values[0], p_values[1], p_values[2]);
		}
	}

		DatumPlaneMapMode DatumPlaneMapModeOf(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return static_cast<DatumPlaneMapMode>(static_cast<int>(plane->mapMode));
			}
			return DatumPlaneMapMode::ObjectXY;
		}

		void SetDatumPlaneMapMode(Feature& p_feature, DatumPlaneMapMode p_map_mode)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->mapMode = static_cast<DatumPlaneFeature::MapMode>(
					static_cast<int>(p_map_mode));
			}
		}

		Maths::FVector3 DatumPlaneOffset(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->offset;
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetDatumPlaneOffset(Feature& p_feature, const Maths::FVector3& p_offset)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->offset = p_offset;
			}
		}

		float DatumPlaneRotation(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->rotation;
			}
			return 0.0f;
		}

		void SetDatumPlaneRotation(Feature& p_feature, float p_rotation)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->rotation = p_rotation;
			}
		}

		bool DatumPlaneAutomaticSize(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->automaticSize;
			}
			// An automatic size is the default a plain feature behaves as.
			return true;
		}

		void SetDatumPlaneAutomaticSize(Feature& p_feature, bool p_automatic_size)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->automaticSize = p_automatic_size;
			}
		}

		float DatumPlaneLength(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->length;
			}
			return 40.0f;
		}

		void SetDatumPlaneLength(Feature& p_feature, float p_length)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->length = p_length;
			}
		}

		float DatumPlaneWidth(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->width;
			}
			return 40.0f;
		}

		void SetDatumPlaneWidth(Feature& p_feature, float p_width)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->width = p_width;
			}
		}

		Maths::FVector3 DatumPlaneOrigin(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->origin;
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetDatumPlaneOrigin(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->origin = p_origin;
			}
		}

		Maths::FVector3 DatumPlaneNormal(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->normal;
			}
			return Maths::FVector3(0.0f, 0.0f, 1.0f);
		}

		void SetDatumPlaneNormal(Feature& p_feature, const Maths::FVector3& p_normal)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->normal = p_normal;
			}
		}

		Maths::FVector3 DatumPlaneXAxis(Feature const& p_feature)
		{
			if (auto const* plane = dynamic_cast<DatumPlaneFeature const*>(&p_feature)) {
				return plane->xAxis;
			}
			return Maths::FVector3(1.0f, 0.0f, 0.0f);
		}

		void SetDatumPlaneXAxis(Feature& p_feature, const Maths::FVector3& p_x_axis)
		{
			if (auto* plane = dynamic_cast<DatumPlaneFeature*>(&p_feature)) {
				plane->xAxis = p_x_axis;
			}
		}

		float FilletRadius(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return fillet->radius;
			}
			return 0.5f;
		}

		void SetFilletRadius(Feature& p_feature, float p_radius)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->radius = p_radius;
			}
		}

		float FilletLen(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return fillet->len;
			}
			return 0.0f;
		}

		void SetFilletLen(Feature& p_feature, float p_len)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->len = p_len;
			}
		}

		bool FilletUseAllEdges(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return fillet->useAllEdges;
			}
			return false;
		}

		void SetFilletUseAllEdges(Feature& p_feature, bool p_use_all_edges)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->useAllEdges = p_use_all_edges;
			}
		}

		bool FilletToolSubtractive(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return fillet->toolSubtractive;
			}
			// A convex edge is the default, and it removes material.
			return true;
		}

		void SetFilletToolSubtractive(Feature& p_feature, bool p_tool_subtractive)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->toolSubtractive = p_tool_subtractive;
			}
		}

		Maths::FVector3 FilletOrigin1(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return VectorFrom(fillet->origin1);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletOrigin1(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->origin1[0] = p_origin.x;
				fillet->origin1[1] = p_origin.y;
				fillet->origin1[2] = p_origin.z;
			}
		}

		Maths::FVector3 FilletDir1(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return VectorFrom(fillet->dir1);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletDir1(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->dir1[0] = p_dir.x;
				fillet->dir1[1] = p_dir.y;
				fillet->dir1[2] = p_dir.z;
			}
		}

		Maths::FVector3 FilletOrigin2(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return VectorFrom(fillet->origin2);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletOrigin2(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->origin2[0] = p_origin.x;
				fillet->origin2[1] = p_origin.y;
				fillet->origin2[2] = p_origin.z;
			}
		}

		Maths::FVector3 FilletDir2(Feature const& p_feature)
		{
			if (auto const* fillet = dynamic_cast<FilletFeature const*>(&p_feature)) {
				return VectorFrom(fillet->dir2);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletDir2(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			if (auto* fillet = dynamic_cast<FilletFeature*>(&p_feature)) {
				fillet->dir2[0] = p_dir.x;
				fillet->dir2[1] = p_dir.y;
				fillet->dir2[2] = p_dir.z;
			}
		}

		int ChamferType(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->chamferType;
			}
			return 0;
		}

		void SetChamferType(Feature& p_feature, int p_chamfer_type)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->chamferType = p_chamfer_type;
			}
		}

		float ChamferSize(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->size;
			}
			return 0.5f;
		}

		void SetChamferSize(Feature& p_feature, float p_size)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->size = p_size;
			}
		}

		float ChamferSize2(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->size2;
			}
			return 0.5f;
		}

		void SetChamferSize2(Feature& p_feature, float p_size2)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->size2 = p_size2;
			}
		}

		float ChamferAngle(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->angle;
			}
			return 45.0f;
		}

		void SetChamferAngle(Feature& p_feature, float p_angle)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->angle = p_angle;
			}
		}

		float ChamferLen(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->len;
			}
			return 0.0f;
		}

		void SetChamferLen(Feature& p_feature, float p_len)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->len = p_len;
			}
		}

		bool ChamferFlipDirection(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->flipDirection;
			}
			return false;
		}

		void SetChamferFlipDirection(Feature& p_feature, bool p_flip_direction)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->flipDirection = p_flip_direction;
			}
		}

		bool ChamferUseAllEdges(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->useAllEdges;
			}
			return false;
		}

		void SetChamferUseAllEdges(Feature& p_feature, bool p_use_all_edges)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->useAllEdges = p_use_all_edges;
			}
		}

		bool ChamferToolSubtractive(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return chamfer->toolSubtractive;
			}
			// A convex edge is the default, and it removes material.
			return true;
		}

		void SetChamferToolSubtractive(Feature& p_feature, bool p_tool_subtractive)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->toolSubtractive = p_tool_subtractive;
			}
		}

		Maths::FVector3 ChamferOrigin1(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return VectorFrom(chamfer->origin1);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetChamferOrigin1(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->origin1[0] = p_origin.x;
				chamfer->origin1[1] = p_origin.y;
				chamfer->origin1[2] = p_origin.z;
			}
		}

		Maths::FVector3 ChamferDir1(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return VectorFrom(chamfer->dir1);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetChamferDir1(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->dir1[0] = p_dir.x;
				chamfer->dir1[1] = p_dir.y;
				chamfer->dir1[2] = p_dir.z;
			}
		}

		Maths::FVector3 ChamferOrigin2(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return VectorFrom(chamfer->origin2);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetChamferOrigin2(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->origin2[0] = p_origin.x;
				chamfer->origin2[1] = p_origin.y;
				chamfer->origin2[2] = p_origin.z;
			}
		}

		Maths::FVector3 ChamferDir2(Feature const& p_feature)
		{
			if (auto const* chamfer = dynamic_cast<ChamferFeature const*>(&p_feature)) {
				return VectorFrom(chamfer->dir2);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetChamferDir2(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			if (auto* chamfer = dynamic_cast<ChamferFeature*>(&p_feature)) {
				chamfer->dir2[0] = p_dir.x;
				chamfer->dir2[1] = p_dir.y;
				chamfer->dir2[2] = p_dir.z;
			}
		}

		int PolarMode(Feature const& p_feature)
		{
			if (auto const* polar = dynamic_cast<PolarPatternFeature const*>(&p_feature)) {
				return polar->mode;
			}
			return static_cast<int>(TransformMode::Feature);
		}

		void SetPolarMode(Feature& p_feature, int p_mode)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->mode = p_mode;
			}
		}

		int PolarAxisType(Feature const& p_feature)
		{
			if (auto const* polar = dynamic_cast<PolarPatternFeature const*>(&p_feature)) {
				return polar->axisType;
			}
			return FeatureOps::PolarAxisSketchNormal;
		}

		void SetPolarAxisType(Feature& p_feature, int p_axis_type)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->axisType = p_axis_type;
			}
		}

		int PolarOccurrences(Feature const& p_feature)
		{
			if (auto const* polar = dynamic_cast<PolarPatternFeature const*>(&p_feature)) {
				return polar->occurrences;
			}
			return 4;
		}

		void SetPolarOccurrences(Feature& p_feature, int p_occurrences)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->occurrences = p_occurrences;
			}
		}

		float PolarAngle(Feature const& p_feature)
		{
			if (auto const* polar = dynamic_cast<PolarPatternFeature const*>(&p_feature)) {
				return polar->angle;
			}
			return 360.0f;
		}

		void SetPolarAngle(Feature& p_feature, float p_angle)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->angle = p_angle;
			}
		}

		bool PolarReverse(Feature const& p_feature)
		{
			if (auto const* polar = dynamic_cast<PolarPatternFeature const*>(&p_feature)) {
				return polar->reverse;
			}
			return false;
		}

		void SetPolarReverse(Feature& p_feature, bool p_reverse)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->reverse = p_reverse;
			}
		}

		int LinearMode(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->mode;
			}
			return static_cast<int>(TransformMode::Feature);
		}

		void SetLinearMode(Feature& p_feature, int p_mode)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->mode = p_mode;
			}
		}

		int LinearDirectionType(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->directionType;
			}
			return FeatureOps::LinearDirectionSketchX;
		}

		void SetLinearDirectionType(Feature& p_feature, int p_direction_type)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->directionType = p_direction_type;
			}
		}

		int LinearDimensionMode(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->dimensionMode;
			}
			return FeatureOps::LinearDimensionExtent;
		}

		void SetLinearDimensionMode(Feature& p_feature, int p_dimension_mode)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->dimensionMode = p_dimension_mode;
			}
		}

		int LinearOccurrences(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->occurrences;
			}
			return 2;
		}

		void SetLinearOccurrences(Feature& p_feature, int p_occurrences)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->occurrences = p_occurrences;
			}
		}

		float LinearLength(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->length;
			}
			return 10.0f;
		}

		void SetLinearLength(Feature& p_feature, float p_length)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->length = p_length;
			}
		}

		bool LinearReverse(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->reverse;
			}
			return false;
		}

		void SetLinearReverse(Feature& p_feature, bool p_reverse)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->reverse = p_reverse;
			}
		}

		int LinearDirectionType2(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->directionType2;
			}
			return FeatureOps::LinearDirectionSketchY;
		}

		void SetLinearDirectionType2(Feature& p_feature, int p_direction_type2)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->directionType2 = p_direction_type2;
			}
		}

		int LinearDimensionMode2(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->dimensionMode2;
			}
			return FeatureOps::LinearDimensionExtent;
		}

		void SetLinearDimensionMode2(Feature& p_feature, int p_dimension_mode2)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->dimensionMode2 = p_dimension_mode2;
			}
		}

		int LinearOccurrences2(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->occurrences2;
			}
			return 1;
		}

		void SetLinearOccurrences2(Feature& p_feature, int p_occurrences2)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->occurrences2 = p_occurrences2;
			}
		}

		float LinearLength2(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->length2;
			}
			return 10.0f;
		}

		void SetLinearLength2(Feature& p_feature, float p_length2)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->length2 = p_length2;
			}
		}

		bool LinearReverse2(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return linear->reverse2;
			}
			return false;
		}

		void SetLinearReverse2(Feature& p_feature, bool p_reverse2)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->reverse2 = p_reverse2;
			}
		}

		float ExtrudeLengthForward(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->lengthForward;
			}
			return 10.0f;
		}

		void SetExtrudeLengthForward(Feature& p_feature, float p_length)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->lengthForward = p_length;
			}
		}

		double ExtrudeAngleForward(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->angleForward;
			}
			return 0.0;
		}

		void SetExtrudeAngleForward(Feature& p_feature, double p_angle)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->angleForward = p_angle;
			}
		}

		double ExtrudeLengthRev(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->lengthRev;
			}
			return 10.0;
		}

		void SetExtrudeLengthRev(Feature& p_feature, double p_length)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->lengthRev = p_length;
			}
		}

		double ExtrudeAngleRev(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->angleRev;
			}
			return 0.0;
		}

		void SetExtrudeAngleRev(Feature& p_feature, double p_angle)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->angleRev = p_angle;
			}
		}

		int ExtrudeDirType(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->dirType;
			}
			return 0;
		}

		void SetExtrudeDirType(Feature& p_feature, int p_dir_type)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->dirType = p_dir_type;
			}
		}

		int ExtrudeTypeOf(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->extrudeType;
			}
			return 0;
		}

		void SetExtrudeTypeOf(Feature& p_feature, int p_extrude_type)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->extrudeType = p_extrude_type;
			}
		}

		int ExtrudeAddSubType(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->addSubType;
			}
			return 0;
		}

		void SetExtrudeAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->addSubType = p_add_sub_type;
			}
		}

		int HelixAddSubType(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->addSubType;
			}
			return 0;
		}

		void SetHelixAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->addSubType = p_add_sub_type;
			}
		}

		HelixMode HelixModeOf(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return static_cast<HelixMode>(static_cast<int>(helix->mode));
			}
			return HelixMode::PitchHeightAngle;
		}

		void SetHelixMode(Feature& p_feature, HelixMode p_mode)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->mode = static_cast<HelixFeature::Mode>(static_cast<int>(p_mode));
			}
		}

		HelixAxisMode HelixAxisModeOf(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return static_cast<HelixAxisMode>(static_cast<int>(helix->axisMode));
			}
			return HelixAxisMode::Vertical;
		}

		void SetHelixAxisMode(Feature& p_feature, HelixAxisMode p_axis_mode)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->axisMode = static_cast<HelixFeature::AxisMode>(
					static_cast<int>(p_axis_mode));
			}
		}

		double HelixPitch(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->pitch;
			}
			return 10.0;
		}

		void SetHelixPitch(Feature& p_feature, double p_pitch)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->pitch = p_pitch;
			}
		}

		double HelixHeight(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->height;
			}
			return 10.0;
		}

		void SetHelixHeight(Feature& p_feature, double p_height)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->height = p_height;
			}
		}

		double HelixTurns(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->turns;
			}
			return 1.0;
		}

		void SetHelixTurns(Feature& p_feature, double p_turns)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->turns = p_turns;
			}
		}

		double HelixAngle(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->angle;
			}
			return 0.0;
		}

		void SetHelixAngle(Feature& p_feature, double p_angle)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->angle = p_angle;
			}
		}

		double HelixGrowth(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->growth;
			}
			return 0.0;
		}

		void SetHelixGrowth(Feature& p_feature, double p_growth)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->growth = p_growth;
			}
		}

		bool HelixLeftHanded(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->leftHanded;
			}
			return false;
		}

		void SetHelixLeftHanded(Feature& p_feature, bool p_left_handed)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->leftHanded = p_left_handed;
			}
		}

		bool HelixReversed(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->reversed;
			}
			return false;
		}

		void SetHelixReversed(Feature& p_feature, bool p_reversed)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->reversed = p_reversed;
			}
		}

		Maths::FVector3 HelixAxisBase(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->axisBase;
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetHelixAxisBase(Feature& p_feature, const Maths::FVector3& p_axis_base)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->axisBase = p_axis_base;
			}
		}

		Maths::FVector3 HelixAxisDirection(Feature const& p_feature)
		{
			if (auto const* helix = dynamic_cast<HelixFeature const*>(&p_feature)) {
				return helix->axisDirection;
			}
			return Maths::FVector3(0.0f, 0.0f, 1.0f);
		}

		void SetHelixAxisDirection(
			Feature& p_feature, const Maths::FVector3& p_axis_direction)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->axisDirection = p_axis_direction;
			}
		}

		int PipeAddSubType(Feature const& p_feature)
		{
			if (auto const* pipe = dynamic_cast<PipeFeature const*>(&p_feature)) {
				return pipe->addSubType;
			}
			return 0;
		}

		void SetPipeAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				pipe->addSubType = p_add_sub_type;
			}
		}

		PipeMode PipeModeOf(Feature const& p_feature)
		{
			if (auto const* pipe = dynamic_cast<PipeFeature const*>(&p_feature)) {
				return static_cast<PipeMode>(static_cast<int>(pipe->mode));
			}
			return PipeMode::Standard;
		}

		void SetPipeMode(Feature& p_feature, PipeMode p_mode)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				pipe->mode = static_cast<PipeFeature::Mode>(static_cast<int>(p_mode));
			}
		}

		PipeTransition PipeTransitionOf(Feature const& p_feature)
		{
			if (auto const* pipe = dynamic_cast<PipeFeature const*>(&p_feature)) {
				return static_cast<PipeTransition>(static_cast<int>(pipe->transition));
			}
			return PipeTransition::Transformed;
		}

		void SetPipeTransition(Feature& p_feature, PipeTransition p_transition)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				pipe->transition = static_cast<PipeFeature::Transition>(
					static_cast<int>(p_transition));
			}
		}

		Maths::FVector3 PipeBinormal(Feature const& p_feature)
		{
			if (auto const* pipe = dynamic_cast<PipeFeature const*>(&p_feature)) {
				return pipe->binormal;
			}
			return Maths::FVector3(0.0f, 0.0f, 1.0f);
		}

		void SetPipeBinormal(Feature& p_feature, const Maths::FVector3& p_binormal)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				pipe->binormal = p_binormal;
			}
		}

		int MirrorMode(Feature const& p_feature)
		{
			if (auto const* mirror = dynamic_cast<MirrorFeature const*>(&p_feature)) {
				return mirror->mode;
			}
			return static_cast<int>(TransformMode::Feature);
		}

		void SetMirrorMode(Feature& p_feature, int p_mode)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				mirror->mode = p_mode;
			}
		}

		int MirrorPlaneType(Feature const& p_feature)
		{
			if (auto const* mirror = dynamic_cast<MirrorFeature const*>(&p_feature)) {
				return mirror->planeType;
			}
			return FeatureOps::MirrorPlaneSketchNormal;
		}

		void SetMirrorPlaneType(Feature& p_feature, int p_plane_type)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				mirror->planeType = p_plane_type;
			}
		}

		float RevolveAngle(Feature const& p_feature)
		{
			if (auto const* revolve = dynamic_cast<RevolveFeature const*>(&p_feature)) {
				return revolve->angle;
			}
			return 90.0f;
		}

		void SetRevolveAngle(Feature& p_feature, float p_angle)
		{
			if (auto* revolve = dynamic_cast<RevolveFeature*>(&p_feature)) {
				revolve->angle = p_angle;
			}
		}

		int RevolveAddSubType(Feature const& p_feature)
		{
			if (auto const* revolve = dynamic_cast<RevolveFeature const*>(&p_feature)) {
				return revolve->addSubType;
			}
			return 0;
		}

		void SetRevolveAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			if (auto* revolve = dynamic_cast<RevolveFeature*>(&p_feature)) {
				revolve->addSubType = p_add_sub_type;
			}
		}

		int RevolveAxisType(Feature const& p_feature)
		{
			if (auto const* revolve = dynamic_cast<RevolveFeature const*>(&p_feature)) {
				return revolve->axisType;
			}
			return 0;
		}

		void SetRevolveAxisType(Feature& p_feature, int p_axis_type)
		{
			if (auto* revolve = dynamic_cast<RevolveFeature*>(&p_feature)) {
				revolve->axisType = p_axis_type;
			}
		}

		bool RevolveReverse(Feature const& p_feature)
		{
			if (auto const* revolve = dynamic_cast<RevolveFeature const*>(&p_feature)) {
				return revolve->reverse;
			}
			return false;
		}

		void SetRevolveReverse(Feature& p_feature, bool p_reverse)
		{
			if (auto* revolve = dynamic_cast<RevolveFeature*>(&p_feature)) {
				revolve->reverse = p_reverse;
			}
		}

		Maths::FVector3 RevolveOrigin(Feature const& p_feature)
		{
			if (auto const* revolve = dynamic_cast<RevolveFeature const*>(&p_feature)) {
				return VectorFrom(revolve->origin);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetRevolveOrigin(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (auto* revolve = dynamic_cast<RevolveFeature*>(&p_feature)) {
				revolve->origin[0] = p_origin.x;
				revolve->origin[1] = p_origin.y;
				revolve->origin[2] = p_origin.z;
			}
		}

		// ---- datum line ------------------------------------------------------------------

		Maths::FVector3 DatumLineOriginValue(Feature const& p_feature)
		{
			if (auto const* line = dynamic_cast<DatumLineFeature const*>(&p_feature)) {
				return line->origin;
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetDatumLineOriginValue(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (auto* line = dynamic_cast<DatumLineFeature*>(&p_feature)) {
				line->origin = p_origin;
			}
		}

		Maths::FVector3 DatumLineDirectionValue(Feature const& p_feature)
		{
			if (auto const* line = dynamic_cast<DatumLineFeature const*>(&p_feature)) {
				return line->direction;
			}
			return Maths::FVector3(0.0f, 0.0f, 1.0f);
		}

		void SetDatumLineDirectionValue(
			Feature& p_feature, const Maths::FVector3& p_direction)
		{
			if (auto* line = dynamic_cast<DatumLineFeature*>(&p_feature)) {
				line->direction = p_direction;
			}
		}

		float DatumLineLengthValue(Feature const& p_feature)
		{
			if (auto const* line = dynamic_cast<DatumLineFeature const*>(&p_feature)) {
				return line->length;
			}
			return 10.0f;
		}

		void SetDatumLineLengthValue(Feature& p_feature, float p_length)
		{
			if (auto* line = dynamic_cast<DatumLineFeature*>(&p_feature)) {
				line->length = p_length;
			}
		}

		// ---- thickness -------------------------------------------------------------------

		float ThicknessValueValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return thickness->thickNessValue;
			}
			return 0.5f;
		}

		void SetThicknessValueValue(Feature& p_feature, float p_value)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->thickNessValue = p_value;
			}
		}

		float ThicknessScaleValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return thickness->scale;
			}
			return 1.0f;
		}

		void SetThicknessScaleValue(Feature& p_feature, float p_scale)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->scale = p_scale;
			}
		}

		int ThicknessModeValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return thickness->mode;
			}
			return 0;
		}

		void SetThicknessModeValue(Feature& p_feature, int p_mode)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->mode = p_mode;
			}
		}

		int ThicknessJoinTypeValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return thickness->joinType;
			}
			return 0;
		}

		void SetThicknessJoinTypeValue(Feature& p_feature, int p_join_type)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->joinType = p_join_type;
			}
		}

		bool ThicknessReverseValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return thickness->reverse;
			}
			return false;
		}

		void SetThicknessReverseValue(Feature& p_feature, bool p_reverse)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->reverse = p_reverse;
			}
		}

		bool ThicknessIntersectionValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return thickness->intersection;
			}
			return false;
		}

		void SetThicknessIntersectionValue(Feature& p_feature, bool p_intersection)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->intersection = p_intersection;
			}
		}

		Maths::FVector3 ThicknessDirValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return VectorFrom(thickness->dir);
			}
			return Maths::FVector3(0.0f, 0.0f, 1.0f);
		}

		void SetThicknessDirValue(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->dir[0] = p_dir.x;
				thickness->dir[1] = p_dir.y;
				thickness->dir[2] = p_dir.z;
			}
		}

		Maths::FVector3 ThicknessMidPointValue(Feature const& p_feature)
		{
			if (auto const* thickness = dynamic_cast<ThicknessFeature const*>(&p_feature)) {
				return VectorFrom(thickness->midPoint);
			}
			return Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetThicknessMidPointValue(
			Feature& p_feature, const Maths::FVector3& p_mid_point)
		{
			if (auto* thickness = dynamic_cast<ThicknessFeature*>(&p_feature)) {
				thickness->midPoint[0] = p_mid_point.x;
				thickness->midPoint[1] = p_mid_point.y;
				thickness->midPoint[2] = p_mid_point.z;
			}
		}

		// ---- loft ------------------------------------------------------------------------

		int LoftAddSubTypeValue(Feature const& p_feature)
		{
			if (auto const* loft = dynamic_cast<LoftFeature const*>(&p_feature)) {
				return loft->addSubType;
			}
			return 0;
		}

		void SetLoftAddSubTypeValue(Feature& p_feature, int p_add_sub_type)
		{
			if (auto* loft = dynamic_cast<LoftFeature*>(&p_feature)) {
				loft->addSubType = p_add_sub_type;
			}
		}

		bool LoftRuledValue(Feature const& p_feature)
		{
			if (auto const* loft = dynamic_cast<LoftFeature const*>(&p_feature)) {
				return loft->ruled;
			}
			return false;
		}

		void SetLoftRuledValue(Feature& p_feature, bool p_ruled)
		{
			if (auto* loft = dynamic_cast<LoftFeature*>(&p_feature)) {
				loft->ruled = p_ruled;
			}
		}

		bool LoftClosedValue(Feature const& p_feature)
		{
			if (auto const* loft = dynamic_cast<LoftFeature const*>(&p_feature)) {
				return loft->closed;
			}
			return false;
		}

		void SetLoftClosedValue(Feature& p_feature, bool p_closed)
		{
			if (auto* loft = dynamic_cast<LoftFeature*>(&p_feature)) {
				loft->closed = p_closed;
			}
		}

	namespace
	{
		int GetDatumPlaneMapModeAsInt(Feature const& p_feature)
		{
			return static_cast<int>(DatumPlaneMapModeOf(p_feature));
		}

		void SetDatumPlaneMapModeFromInt(Feature& p_feature, int p_value)
		{
			SetDatumPlaneMapMode(p_feature, static_cast<DatumPlaneMapMode>(p_value));
		}

		int GetHelixModeAsInt(Feature const& p_feature)
		{
			return static_cast<int>(HelixModeOf(p_feature));
		}

		void SetHelixModeFromInt(Feature& p_feature, int p_value)
		{
			SetHelixMode(p_feature, static_cast<HelixMode>(p_value));
		}

		int GetHelixAxisModeAsInt(Feature const& p_feature)
		{
			return static_cast<int>(HelixAxisModeOf(p_feature));
		}

		void SetHelixAxisModeFromInt(Feature& p_feature, int p_value)
		{
			SetHelixAxisMode(p_feature, static_cast<HelixAxisMode>(p_value));
		}

		int GetPipeModeAsInt(Feature const& p_feature)
		{
			return static_cast<int>(PipeModeOf(p_feature));
		}

		void SetPipeModeFromInt(Feature& p_feature, int p_value)
		{
			SetPipeMode(p_feature, static_cast<PipeMode>(p_value));
		}

		int GetPipeTransitionAsInt(Feature const& p_feature)
		{
			return static_cast<int>(PipeTransitionOf(p_feature));
		}

		void SetPipeTransitionFromInt(Feature& p_feature, int p_value)
		{
			SetPipeTransition(p_feature, static_cast<PipeTransition>(p_value));
		}

		struct FloatAccessor
		{
			FeaturePropertyId id;
			float (*get)(Feature const&);
			void (*set)(Feature&, float);
		};

		const FloatAccessor kFloatAccessors[] =
		{
			{ FeaturePropertyId::DatumPlaneRotation, &DatumPlaneRotation, &SetDatumPlaneRotation },
			{ FeaturePropertyId::DatumPlaneLength, &DatumPlaneLength, &SetDatumPlaneLength },
			{ FeaturePropertyId::DatumPlaneWidth, &DatumPlaneWidth, &SetDatumPlaneWidth },
			{ FeaturePropertyId::FilletRadius, &FilletRadius, &SetFilletRadius },
			{ FeaturePropertyId::FilletLen, &FilletLen, &SetFilletLen },
			{ FeaturePropertyId::ChamferSize, &ChamferSize, &SetChamferSize },
			{ FeaturePropertyId::ChamferSize2, &ChamferSize2, &SetChamferSize2 },
			{ FeaturePropertyId::ChamferAngle, &ChamferAngle, &SetChamferAngle },
			{ FeaturePropertyId::ChamferLen, &ChamferLen, &SetChamferLen },
			{ FeaturePropertyId::PolarAngle, &PolarAngle, &SetPolarAngle },
			{ FeaturePropertyId::LinearLength, &LinearLength, &SetLinearLength },
			{ FeaturePropertyId::LinearLength2, &LinearLength2, &SetLinearLength2 },
			{ FeaturePropertyId::ExtrudeLengthForward, &ExtrudeLengthForward, &SetExtrudeLengthForward },
			{ FeaturePropertyId::RevolveAngle, &RevolveAngle, &SetRevolveAngle },
			{ FeaturePropertyId::DatumLineLength, &DatumLineLengthValue, &SetDatumLineLengthValue },
			{ FeaturePropertyId::ThicknessValue, &ThicknessValueValue, &SetThicknessValueValue },
			{ FeaturePropertyId::ThicknessScale, &ThicknessScaleValue, &SetThicknessScaleValue },
		};

		struct DoubleAccessor
		{
			FeaturePropertyId id;
			double (*get)(Feature const&);
			void (*set)(Feature&, double);
		};

		const DoubleAccessor kDoubleAccessors[] =
		{
			{ FeaturePropertyId::ExtrudeAngleForward, &ExtrudeAngleForward, &SetExtrudeAngleForward },
			{ FeaturePropertyId::ExtrudeLengthRev, &ExtrudeLengthRev, &SetExtrudeLengthRev },
			{ FeaturePropertyId::ExtrudeAngleRev, &ExtrudeAngleRev, &SetExtrudeAngleRev },
			{ FeaturePropertyId::HelixPitch, &HelixPitch, &SetHelixPitch },
			{ FeaturePropertyId::HelixHeight, &HelixHeight, &SetHelixHeight },
			{ FeaturePropertyId::HelixTurns, &HelixTurns, &SetHelixTurns },
			{ FeaturePropertyId::HelixAngle, &HelixAngle, &SetHelixAngle },
			{ FeaturePropertyId::HelixGrowth, &HelixGrowth, &SetHelixGrowth },
		};

		struct IntAccessor
		{
			FeaturePropertyId id;
			int (*get)(Feature const&);
			void (*set)(Feature&, int);
		};

		const IntAccessor kIntAccessors[] =
		{
			{ FeaturePropertyId::ChamferType, &ChamferType, &SetChamferType },
			{ FeaturePropertyId::PolarMode, &PolarMode, &SetPolarMode },
			{ FeaturePropertyId::PolarAxisType, &PolarAxisType, &SetPolarAxisType },
			{ FeaturePropertyId::PolarOccurrences, &PolarOccurrences, &SetPolarOccurrences },
			{ FeaturePropertyId::LinearMode, &LinearMode, &SetLinearMode },
			{ FeaturePropertyId::LinearDirectionType, &LinearDirectionType, &SetLinearDirectionType },
			{ FeaturePropertyId::LinearDimensionMode, &LinearDimensionMode, &SetLinearDimensionMode },
			{ FeaturePropertyId::LinearOccurrences, &LinearOccurrences, &SetLinearOccurrences },
			{ FeaturePropertyId::LinearDirectionType2, &LinearDirectionType2, &SetLinearDirectionType2 },
			{ FeaturePropertyId::LinearDimensionMode2, &LinearDimensionMode2, &SetLinearDimensionMode2 },
			{ FeaturePropertyId::LinearOccurrences2, &LinearOccurrences2, &SetLinearOccurrences2 },
			{ FeaturePropertyId::ExtrudeDirType, &ExtrudeDirType, &SetExtrudeDirType },
			{ FeaturePropertyId::ExtrudeType, &ExtrudeTypeOf, &SetExtrudeTypeOf },
			{ FeaturePropertyId::ExtrudeAddSubType, &ExtrudeAddSubType, &SetExtrudeAddSubType },
			{ FeaturePropertyId::HelixAddSubType, &HelixAddSubType, &SetHelixAddSubType },
			{ FeaturePropertyId::PipeAddSubType, &PipeAddSubType, &SetPipeAddSubType },
			{ FeaturePropertyId::MirrorMode, &MirrorMode, &SetMirrorMode },
			{ FeaturePropertyId::MirrorPlaneType, &MirrorPlaneType, &SetMirrorPlaneType },
			{ FeaturePropertyId::RevolveAddSubType, &RevolveAddSubType, &SetRevolveAddSubType },
			{ FeaturePropertyId::RevolveAxisType, &RevolveAxisType, &SetRevolveAxisType },
			{ FeaturePropertyId::DatumPlaneMapMode, &GetDatumPlaneMapModeAsInt, &SetDatumPlaneMapModeFromInt },
			{ FeaturePropertyId::HelixMode, &GetHelixModeAsInt, &SetHelixModeFromInt },
			{ FeaturePropertyId::HelixAxisMode, &GetHelixAxisModeAsInt, &SetHelixAxisModeFromInt },
			{ FeaturePropertyId::PipeMode, &GetPipeModeAsInt, &SetPipeModeFromInt },
			{ FeaturePropertyId::PipeTransition, &GetPipeTransitionAsInt, &SetPipeTransitionFromInt },
			{ FeaturePropertyId::ThicknessMode, &ThicknessModeValue, &SetThicknessModeValue },
			{ FeaturePropertyId::ThicknessJoinType, &ThicknessJoinTypeValue, &SetThicknessJoinTypeValue },
			{ FeaturePropertyId::LoftAddSubType, &LoftAddSubTypeValue, &SetLoftAddSubTypeValue },
		};

		struct BoolAccessor
		{
			FeaturePropertyId id;
			bool (*get)(Feature const&);
			void (*set)(Feature&, bool);
		};

		bool ToolSubtractiveOf(Feature const& p_feature)
		{
			return p_feature.isToolSubtractive();
		}

		const BoolAccessor kBoolAccessors[] =
		{
			{ FeaturePropertyId::DatumPlaneAutomaticSize, &DatumPlaneAutomaticSize, &SetDatumPlaneAutomaticSize },
			{ FeaturePropertyId::FilletUseAllEdges, &FilletUseAllEdges, &SetFilletUseAllEdges },
			{ FeaturePropertyId::FilletToolSubtractive, &FilletToolSubtractive, &SetFilletToolSubtractive },
			{ FeaturePropertyId::ChamferFlipDirection, &ChamferFlipDirection, &SetChamferFlipDirection },
			{ FeaturePropertyId::ChamferUseAllEdges, &ChamferUseAllEdges, &SetChamferUseAllEdges },
			{ FeaturePropertyId::ChamferToolSubtractive, &ChamferToolSubtractive, &SetChamferToolSubtractive },
			{ FeaturePropertyId::PolarReverse, &PolarReverse, &SetPolarReverse },
			{ FeaturePropertyId::LinearReverse, &LinearReverse, &SetLinearReverse },
			{ FeaturePropertyId::LinearReverse2, &LinearReverse2, &SetLinearReverse2 },
			{ FeaturePropertyId::HelixLeftHanded, &HelixLeftHanded, &SetHelixLeftHanded },
			{ FeaturePropertyId::HelixReversed, &HelixReversed, &SetHelixReversed },
			{ FeaturePropertyId::RevolveReverse, &RevolveReverse, &SetRevolveReverse },
			{ FeaturePropertyId::ThicknessReverse, &ThicknessReverseValue, &SetThicknessReverseValue },
			{ FeaturePropertyId::ThicknessIntersection, &ThicknessIntersectionValue, &SetThicknessIntersectionValue },
			{ FeaturePropertyId::LoftRuled, &LoftRuledValue, &SetLoftRuledValue },
			{ FeaturePropertyId::LoftClosed, &LoftClosedValue, &SetLoftClosedValue },
			// Computed on the model: read-only, no setter.
			{ FeaturePropertyId::ToolSubtractive, &ToolSubtractiveOf, nullptr },
		};

		struct VectorAccessor
		{
			FeaturePropertyId id;
			Maths::FVector3 (*get)(Feature const&);
			void (*set)(Feature&, const Maths::FVector3&);
		};

		const VectorAccessor kVectorAccessors[] =
		{
			{ FeaturePropertyId::DatumPlaneOffset, &DatumPlaneOffset, &SetDatumPlaneOffset },
			{ FeaturePropertyId::DatumPlaneOrigin, &DatumPlaneOrigin, &SetDatumPlaneOrigin },
			{ FeaturePropertyId::DatumPlaneNormal, &DatumPlaneNormal, &SetDatumPlaneNormal },
			{ FeaturePropertyId::DatumPlaneXAxis, &DatumPlaneXAxis, &SetDatumPlaneXAxis },
			{ FeaturePropertyId::FilletOrigin1, &FilletOrigin1, &SetFilletOrigin1 },
			{ FeaturePropertyId::FilletDir1, &FilletDir1, &SetFilletDir1 },
			{ FeaturePropertyId::FilletOrigin2, &FilletOrigin2, &SetFilletOrigin2 },
			{ FeaturePropertyId::FilletDir2, &FilletDir2, &SetFilletDir2 },
			{ FeaturePropertyId::ChamferOrigin1, &ChamferOrigin1, &SetChamferOrigin1 },
			{ FeaturePropertyId::ChamferDir1, &ChamferDir1, &SetChamferDir1 },
			{ FeaturePropertyId::ChamferOrigin2, &ChamferOrigin2, &SetChamferOrigin2 },
			{ FeaturePropertyId::ChamferDir2, &ChamferDir2, &SetChamferDir2 },
			{ FeaturePropertyId::HelixAxisBase, &HelixAxisBase, &SetHelixAxisBase },
			{ FeaturePropertyId::HelixAxisDirection, &HelixAxisDirection, &SetHelixAxisDirection },
			{ FeaturePropertyId::PipeBinormal, &PipeBinormal, &SetPipeBinormal },
			{ FeaturePropertyId::RevolveOrigin, &RevolveOrigin, &SetRevolveOrigin },
			{ FeaturePropertyId::DatumLineOrigin, &DatumLineOriginValue, &SetDatumLineOriginValue },
			{ FeaturePropertyId::DatumLineDirection, &DatumLineDirectionValue, &SetDatumLineDirectionValue },
			{ FeaturePropertyId::ThicknessDir, &ThicknessDirValue, &SetThicknessDirValue },
			{ FeaturePropertyId::ThicknessMidPoint, &ThicknessMidPointValue, &SetThicknessMidPointValue },
		};

		// ---- text / string-list fields ------------------------------------------------------

		std::string FeatureNameValue(Feature const& p_feature)
		{
			return p_feature.GetName();
		}

		void SetFeatureNameValue(Feature& p_feature, const std::string& p_name)
		{
			p_feature.SetName(p_name);
		}

		std::string FeatureTagValue(Feature const& p_feature)
		{
			return p_feature.GetTag();
		}

		void SetFeatureTagValue(Feature& p_feature, const std::string& p_tag)
		{
			p_feature.SetTag(p_tag);
		}

		std::string FeatureSourcePathValue(Feature const& p_feature)
		{
			if (auto const* shape = dynamic_cast<Feature3D const*>(&p_feature)) {
				return shape->GetSourcePath();
			}
			return {};
		}

		void SetFeatureSourcePathValue(Feature& p_feature, const std::string& p_path)
		{
			if (auto* shape = dynamic_cast<Feature3D*>(&p_feature)) {
				shape->SetSourcePath(p_path);
			}
		}

		std::string ExtrudeUpToFaceReferenceValue(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->upToFaceRef;
			}
			return {};
		}

		void SetExtrudeUpToFaceReferenceValue(
			Feature& p_feature, const std::string& p_reference)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->upToFaceRef = p_reference;
			}
		}

		std::vector<std::string> ExtrudeUpToFaceNamesValue(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->upToFaceNames;
			}
			return {};
		}

		void SetExtrudeUpToFaceNamesValue(
			Feature& p_feature, const std::vector<std::string>& p_names)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->upToFaceNames = p_names;
			}
		}

		struct TextAccessor
		{
			FeaturePropertyId id;
			std::string (*get)(Feature const&);
			void (*set)(Feature&, const std::string&);
		};

		const TextAccessor kTextAccessors[] =
		{
			{ FeaturePropertyId::Name, &FeatureNameValue, &SetFeatureNameValue },
			{ FeaturePropertyId::Tag, &FeatureTagValue, &SetFeatureTagValue },
			{ FeaturePropertyId::FeatureSourcePath,
				&FeatureSourcePathValue, &SetFeatureSourcePathValue },
			{ FeaturePropertyId::ExtrudeUpToFaceReference,
				&ExtrudeUpToFaceReferenceValue, &SetExtrudeUpToFaceReferenceValue },
		};

		struct StringsAccessor
		{
			FeaturePropertyId id;
			std::vector<std::string> (*get)(Feature const&);
			void (*set)(Feature&, const std::vector<std::string>&);
		};

		const StringsAccessor kStringsAccessors[] =
		{
			{ FeaturePropertyId::ExtrudeUpToFaceNames,
				&ExtrudeUpToFaceNamesValue, &SetExtrudeUpToFaceNamesValue },
		};

	}

	bool GetFloat(Feature const& p_feature, uint32_t p_property, float& p_out)
	{
		for (const FloatAccessor& e : kFloatAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_out = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetFloat(Feature& p_feature, uint32_t p_property, float p_value)
	{
		for (const FloatAccessor& e : kFloatAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, p_value);
				return true;
			}
		}
		return false;
	}
	bool GetDouble(Feature const& p_feature, uint32_t p_property, double& p_out)
	{
		for (const DoubleAccessor& e : kDoubleAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_out = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetDouble(Feature& p_feature, uint32_t p_property, double p_value)
	{
		for (const DoubleAccessor& e : kDoubleAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, p_value);
				return true;
			}
		}
		return false;
	}
	bool GetInt(Feature const& p_feature, uint32_t p_property, int& p_out)
	{
		for (const IntAccessor& e : kIntAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_out = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetInt(Feature& p_feature, uint32_t p_property, int p_value)
	{
		for (const IntAccessor& e : kIntAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, p_value);
				return true;
			}
		}
		return false;
	}
	bool GetBool(Feature const& p_feature, uint32_t p_property, bool& p_out)
	{
		for (const BoolAccessor& e : kBoolAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_out = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetBool(Feature& p_feature, uint32_t p_property, bool p_value)
	{
		for (const BoolAccessor& e : kBoolAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				if (e.set == nullptr)
				{
					return false;
				}
				e.set(p_feature, p_value);
				return true;
			}
		}
		return false;
	}
	bool GetVector(
		Feature const& p_feature, uint32_t p_property, Maths::FVector3& p_out)
	{
		for (const VectorAccessor& e : kVectorAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_out = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetVector(
		Feature& p_feature, uint32_t p_property, const Maths::FVector3& p_value)
	{
		for (const VectorAccessor& e : kVectorAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, p_value);
				return true;
			}
		}
		return false;
	}

	// ---- geometry-typed parameters (gp_Vec / gp_Ax1 / gp_Ax2) -----------------------------

	namespace
	{
		gp_Vec ExtrudeDirectionValue(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->finalDir;
			}
			return gp_Vec(0.0, 0.0, 1.0);
		}

		void SetExtrudeDirectionValue(Feature& p_feature, const gp_Vec& p_direction)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->finalDir = p_direction;
			}
		}

		gp_Ax1 RevolveAxisValue(Feature const& p_feature)
		{
			if (auto const* revolve = dynamic_cast<RevolveFeature const*>(&p_feature)) {
				return revolve->axis;
			}
			return gp_Ax1();
		}

		void SetRevolveAxisValue(Feature& p_feature, const gp_Ax1& p_axis)
		{
			if (auto* revolve = dynamic_cast<RevolveFeature*>(&p_feature)) {
				revolve->axis = p_axis;
			}
		}

		gp_Ax1 PolarAxisValue(Feature const& p_feature)
		{
			if (auto const* polar = dynamic_cast<PolarPatternFeature const*>(&p_feature)) {
				return polar->axis;
			}
			return gp_Ax1();
		}

		void SetPolarAxisValue(Feature& p_feature, const gp_Ax1& p_axis)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->axis = p_axis;
			}
		}

		gp_Ax2 MirrorPlaneValue(Feature const& p_feature)
		{
			if (auto const* mirror = dynamic_cast<MirrorFeature const*>(&p_feature)) {
				return mirror->plane;
			}
			return gp_Ax2();
		}

		void SetMirrorPlaneValue(Feature& p_feature, const gp_Ax2& p_plane)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				mirror->plane = p_plane;
			}
		}

		gp_Vec LinearDirectionValue(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return gp_Vec(linear->direction);
			}
			return gp_Vec(0.0, 0.0, 1.0);
		}

		void SetLinearDirectionValue(Feature& p_feature, const gp_Vec& p_direction)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->direction = gp_Dir(p_direction);
			}
		}

		gp_Vec LinearDirection2Value(Feature const& p_feature)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return gp_Vec(linear->direction2);
			}
			return gp_Vec(0.0, 1.0, 0.0);
		}

		void SetLinearDirection2Value(Feature& p_feature, const gp_Vec& p_direction)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->direction2 = gp_Dir(p_direction);
			}
		}

		struct VecAccessor
		{
			FeaturePropertyId id;
			gp_Vec (*get)(Feature const&);
			void (*set)(Feature&, const gp_Vec&);
		};

		struct AxisAccessor
		{
			FeaturePropertyId id;
			gp_Ax1 (*get)(Feature const&);
			void (*set)(Feature&, const gp_Ax1&);
		};

		struct PlaneAccessor
		{
			FeaturePropertyId id;
			gp_Ax2 (*get)(Feature const&);
			void (*set)(Feature&, const gp_Ax2&);
		};

		const VecAccessor kVecAccessors[] =
		{
			{ FeaturePropertyId::ExtrudeDirection,
				&ExtrudeDirectionValue, &SetExtrudeDirectionValue },
			{ FeaturePropertyId::LinearDirection,
				&LinearDirectionValue, &SetLinearDirectionValue },
			{ FeaturePropertyId::LinearDirection2,
				&LinearDirection2Value, &SetLinearDirection2Value },
		};

		const AxisAccessor kAxisAccessors[] =
		{
			{ FeaturePropertyId::RevolveAxis, &RevolveAxisValue, &SetRevolveAxisValue },
			{ FeaturePropertyId::PolarAxis, &PolarAxisValue, &SetPolarAxisValue },
		};

		const PlaneAccessor kPlaneAccessors[] =
		{
			{ FeaturePropertyId::MirrorPlane, &MirrorPlaneValue, &SetMirrorPlaneValue },
		};
	}

	bool GetVec(
		Feature const& p_feature, uint32_t p_property, Maths::FVector3& p_direction)
	{
		for (const VecAccessor& e : kVecAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				const gp_Vec value = e.get(p_feature);
				p_direction = Maths::FVector3(
					static_cast<float>(value.X()),
					static_cast<float>(value.Y()),
					static_cast<float>(value.Z()));
				return true;
			}
		}
		return false;
	}

	bool SetVec(
		Feature& p_feature, uint32_t p_property, const Maths::FVector3& p_direction)
	{
		for (const VecAccessor& e : kVecAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, gp_Vec(p_direction.x, p_direction.y, p_direction.z));
				return true;
			}
		}
		return false;
	}

	bool GetAxis(
		Feature const& p_feature,
		uint32_t p_property,
		Maths::FVector3& p_origin,
		Maths::FVector3& p_direction)
	{
		for (const AxisAccessor& e : kAxisAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				const gp_Ax1 axis = e.get(p_feature);
				const gp_Pnt& location = axis.Location();
				const gp_Dir& direction = axis.Direction();
				p_origin = Maths::FVector3(
					static_cast<float>(location.X()),
					static_cast<float>(location.Y()),
					static_cast<float>(location.Z()));
				p_direction = Maths::FVector3(
					static_cast<float>(direction.X()),
					static_cast<float>(direction.Y()),
					static_cast<float>(direction.Z()));
				return true;
			}
		}
		return false;
	}

	bool SetAxis(
		Feature& p_feature,
		uint32_t p_property,
		const Maths::FVector3& p_origin,
		const Maths::FVector3& p_direction)
	{
		for (const AxisAccessor& e : kAxisAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, gp_Ax1(
					gp_Pnt(p_origin.x, p_origin.y, p_origin.z),
					gp_Dir(p_direction.x, p_direction.y, p_direction.z)));
				return true;
			}
		}
		return false;
	}

	bool GetPlane(
		Feature const& p_feature,
		uint32_t p_property,
		Maths::FVector3& p_origin,
		Maths::FVector3& p_normal)
	{
		for (const PlaneAccessor& e : kPlaneAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				const gp_Ax2 plane = e.get(p_feature);
				const gp_Pnt& location = plane.Location();
				const gp_Dir& direction = plane.Direction();
				p_origin = Maths::FVector3(
					static_cast<float>(location.X()),
					static_cast<float>(location.Y()),
					static_cast<float>(location.Z()));
				p_normal = Maths::FVector3(
					static_cast<float>(direction.X()),
					static_cast<float>(direction.Y()),
					static_cast<float>(direction.Z()));
				return true;
			}
		}
		return false;
	}

	bool SetPlane(
		Feature& p_feature,
		uint32_t p_property,
		const Maths::FVector3& p_origin,
		const Maths::FVector3& p_normal)
	{
		for (const PlaneAccessor& e : kPlaneAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, gp_Ax2(
					gp_Pnt(p_origin.x, p_origin.y, p_origin.z),
					gp_Dir(p_normal.x, p_normal.y, p_normal.z)));
				return true;
			}
		}
		return false;
	}

	// ---- feature links --------------------------------------------------------------------

	namespace
	{
		Feature* HelixAxisFeatureLink(Feature& p_feature)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				return helix->axisFeature;
			}
			return nullptr;
		}

		void SetHelixAxisFeatureLink(Feature& p_feature, Feature* p_axis)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->axisFeature = p_axis;
			}
		}

		Feature* PipeSpineLink(Feature& p_feature)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				return pipe->spineFeature;
			}
			return nullptr;
		}

		void SetPipeSpineLink(Feature& p_feature, Feature* p_spine)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				pipe->spineFeature = p_spine;
			}
		}

		Feature* ExtrudeUpToFaceFeatureLink(Feature& p_feature)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				return extrude->upToFaceFeature;
			}
			return nullptr;
		}

		Feature* ProfileLink(Feature& p_feature)
		{
			if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature)) {
				return profile->getProfile();
			}
			return nullptr;
		}

		void SetProfileLink(Feature& p_feature, Feature* p_profile)
		{
			if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature)) {
				profile->setProfile(dynamic_cast<SketcherFeature*>(p_profile));
			}
		}

		std::vector<Feature*> OriginalsLinks(Feature& p_feature)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				return mirror->originals;
			}
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				return polar->originals;
			}
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				return linear->originals;
			}
			return {};
		}

		void SetOriginalsLinks(
			Feature& p_feature, const std::vector<Feature*>& p_originals)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				mirror->originals = p_originals;
				return;
			}
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->originals = p_originals;
				return;
			}
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				linear->originals = p_originals;
			}
		}

		std::vector<Feature*> SectionsLinks(Feature& p_feature)
		{
			if (auto* loft = dynamic_cast<LoftFeature*>(&p_feature)) {
				return loft->sections;
			}
			return {};
		}

		void SetSectionsLinks(
			Feature& p_feature, const std::vector<Feature*>& p_sections)
		{
			if (auto* loft = dynamic_cast<LoftFeature*>(&p_feature)) {
				loft->sections = p_sections;
			}
		}

		Feature* BaseFeatureLink(Feature& p_feature)
		{
			return p_feature.getBaseFeature();
		}

		void SetBaseFeatureLink(Feature& p_feature, Feature* p_base)
		{
			p_feature.setBaseFeature(p_base);
		}

		struct LinkAccessor
		{
			FeaturePropertyId id;
			Feature* (*get)(Feature&);
			void (*set)(Feature&, Feature*);
		};

		struct LinksAccessor
		{
			FeaturePropertyId id;
			std::vector<Feature*> (*get)(Feature&);
			void (*set)(Feature&, const std::vector<Feature*>&);
		};

		const LinkAccessor kLinkAccessors[] =
		{
			{ FeaturePropertyId::HelixAxisFeature,
				&HelixAxisFeatureLink, &SetHelixAxisFeatureLink },
			{ FeaturePropertyId::PipeSpine, &PipeSpineLink, &SetPipeSpineLink },
			{ FeaturePropertyId::ExtrudeUpToFaceFeature,
				&ExtrudeUpToFaceFeatureLink, nullptr },
			{ FeaturePropertyId::Profile, &ProfileLink, &SetProfileLink },
			{ FeaturePropertyId::BaseFeature, &BaseFeatureLink, &SetBaseFeatureLink },
		};

		const LinksAccessor kLinksAccessors[] =
		{
			{ FeaturePropertyId::Originals, &OriginalsLinks, &SetOriginalsLinks },
			{ FeaturePropertyId::Sections, &SectionsLinks, &SetSectionsLinks },
		};
	}

	bool GetLink(Feature& p_feature, uint32_t p_property, Feature*& p_linked)
	{
		for (const LinkAccessor& e : kLinkAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_linked = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetLink(Feature& p_feature, uint32_t p_property, Feature* p_linked)
	{
		for (const LinkAccessor& e : kLinkAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				if (e.set == nullptr)
				{
					return false;
				}
				e.set(p_feature, p_linked);
				return true;
			}
		}
		return false;
	}

	bool GetLinks(
		Feature& p_feature, uint32_t p_property, std::vector<Feature*>& p_linked)
	{
		for (const LinksAccessor& e : kLinksAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_linked = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetLinks(
		Feature& p_feature,
		uint32_t p_property,
		const std::vector<Feature*>& p_linked)
	{
		for (const LinksAccessor& e : kLinksAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, p_linked);
				return true;
			}
		}
		return false;
	}

	bool GetSubValues(Feature const& p_feature, std::vector<std::string>& p_values)
	{
		p_values = p_feature.getSubValues();
		return true;
	}

	bool SetSubValues(Feature& p_feature, const std::vector<std::string>& p_values)
	{
		p_feature.setSubValues(p_values);
		return true;
	}

	bool GetReferenceNames(
		Feature const& p_feature, std::vector<std::vector<std::string>>& p_names)
	{
		p_names = p_feature.getReferenceNames();
		return true;
	}

	bool SetReferenceNames(
		Feature& p_feature, const std::vector<std::vector<std::string>>& p_names)
	{
		p_feature.setReferenceNames(p_names);
		return true;
	}

	bool GetText(Feature const& p_feature, uint32_t p_property, std::string& p_out)
	{
		for (const TextAccessor& e : kTextAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_out = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetText(
		Feature& p_feature, uint32_t p_property, const std::string& p_value)
	{
		for (const TextAccessor& e : kTextAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, p_value);
				return true;
			}
		}
		return false;
	}

	bool GetStrings(
		Feature const& p_feature, uint32_t p_property, std::vector<std::string>& p_out)
	{
		for (const StringsAccessor& e : kStringsAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				p_out = e.get(p_feature);
				return true;
			}
		}
		return false;
	}

	bool SetStrings(
		Feature& p_feature,
		uint32_t p_property,
		const std::vector<std::string>& p_value)
	{
		for (const StringsAccessor& e : kStringsAccessors)
		{
			if (static_cast<uint32_t>(e.id) == p_property)
			{
				e.set(p_feature, p_value);
				return true;
			}
		}
		return false;
	}

	FeatureSnapshot CaptureSnapshot(Feature& p_feature)
	{
		FeatureSnapshot snapshot;
		snapshot.feature = p_feature.GetGeometryHandle();
		const auto put = [&snapshot](FeaturePropertyId p_id, FeatureSnapshotValue p_value) {
			snapshot.values.emplace(static_cast<uint32_t>(p_id), std::move(p_value));
		};

		for (const FloatAccessor& e : kFloatAccessors)
		{
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Number;
			value.number = static_cast<double>(e.get(p_feature));
			put(e.id, std::move(value));
		}
		for (const DoubleAccessor& e : kDoubleAccessors)
		{
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Number;
			value.number = e.get(p_feature);
			put(e.id, std::move(value));
		}
		for (const IntAccessor& e : kIntAccessors)
		{
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Number;
			value.number = static_cast<double>(e.get(p_feature));
			put(e.id, std::move(value));
		}
		for (const BoolAccessor& e : kBoolAccessors)
		{
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Number;
			value.number = e.get(p_feature) ? 1.0 : 0.0;
			put(e.id, std::move(value));
		}
		for (const VectorAccessor& e : kVectorAccessors)
		{
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Vector;
			value.v1 = e.get(p_feature);
			put(e.id, std::move(value));
		}
		for (const VecAccessor& e : kVecAccessors)
		{
			const gp_Vec vec = e.get(p_feature);
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Vec;
			value.v1 = Maths::FVector3(
				static_cast<float>(vec.X()),
				static_cast<float>(vec.Y()),
				static_cast<float>(vec.Z()));
			put(e.id, std::move(value));
		}
		for (const AxisAccessor& e : kAxisAccessors)
		{
			const gp_Ax1 axis = e.get(p_feature);
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Axis;
			value.v1 = Maths::FVector3(
				static_cast<float>(axis.Location().X()),
				static_cast<float>(axis.Location().Y()),
				static_cast<float>(axis.Location().Z()));
			value.v2 = Maths::FVector3(
				static_cast<float>(axis.Direction().X()),
				static_cast<float>(axis.Direction().Y()),
				static_cast<float>(axis.Direction().Z()));
			put(e.id, std::move(value));
		}
		for (const PlaneAccessor& e : kPlaneAccessors)
		{
			const gp_Ax2 plane = e.get(p_feature);
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Plane;
			value.v1 = Maths::FVector3(
				static_cast<float>(plane.Location().X()),
				static_cast<float>(plane.Location().Y()),
				static_cast<float>(plane.Location().Z()));
			value.v2 = Maths::FVector3(
				static_cast<float>(plane.Direction().X()),
				static_cast<float>(plane.Direction().Y()),
				static_cast<float>(plane.Direction().Z()));
			put(e.id, std::move(value));
		}
		for (const LinkAccessor& e : kLinkAccessors)
		{
			Feature* const linked = e.get(p_feature);
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Link;
			value.link = linked != nullptr ? linked->GetGeometryHandle()
				: Geometry::FeatureHandle{};
			put(e.id, std::move(value));
		}
		for (const LinksAccessor& e : kLinksAccessors)
		{
			const std::vector<Feature*> linked = e.get(p_feature);
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Links;
			value.links.reserve(linked.size());
			for (Feature* const entry : linked)
			{
				value.links.push_back(entry != nullptr ? entry->GetGeometryHandle()
					: Geometry::FeatureHandle{});
			}
			put(e.id, std::move(value));
		}
		for (const TextAccessor& e : kTextAccessors)
		{
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Text;
			value.text = e.get(p_feature);
			put(e.id, std::move(value));
		}
		for (const StringsAccessor& e : kStringsAccessors)
		{
			FeatureSnapshotValue value;
			value.kind = FeatureSnapshotValueKind::Strings;
			value.strings = e.get(p_feature);
			put(e.id, std::move(value));
		}
		snapshot.subValues = p_feature.getSubValues();
		snapshot.referenceNames = p_feature.getReferenceNames();
		snapshot.hasShape = !p_feature.GetTopoShape().isNull();
		snapshot.hasToolShape = !p_feature.getToolShape().isNull();
		return snapshot;
	}
}
