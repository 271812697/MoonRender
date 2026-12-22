#include "feature/FeatureOps.h"

// The restored feature headers carry a Part::TopoShape by value (their tool shape), so the
// complete type has to come first - the same order the other feature sources use.
#include "TopoShape.h"

#include "Sketcher/SketcherObj.h"
#include "core/FeatureEntity.h"
#include "core/component/TopoShapeView.h"
#include "core/component/TopoShapePresentation.h"
#include "feature/ChamferFeature.h"
#include "feature/DatumLineFeature.h"
#include "feature/DatumPlaneFeature.h"
#include "feature/ExtrudeFeature.h"
#include "feature/Feature.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/FeatureManager.h"
#include "feature/FeatureType.h"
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

#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>

#include <TopAbs.hxx>

#include <cstring>
#include <iterator>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			/** One row of the table: the name a document stores, and how to make it.
			 *
			 * The parameters are the ones a document can carry next to the name - the
			 * feature's name, its tag and its "add or subtract" argument. A type that does
			 * not use one of them simply leaves it alone. */
			using CreateFn = Feature* (*)(
				const std::string& p_name,
				const std::string& p_tag,
				int p_addSubType);

			struct Entry
			{
				const char* name;
				CreateFn create;
			};

			/// Writes one of the raw float[3] members (FilletFeature::origin1, ...).
			void SetVector(float (&p_values)[3], float p_x, float p_y, float p_z)
			{
				p_values[0] = p_x;
				p_values[1] = p_y;
				p_values[2] = p_z;
			}

			/// Zeroes one of the raw float[3] members.
			void ClearVector(float (&p_values)[3])
			{
				SetVector(p_values, 0.0f, 0.0f, 0.0f);
			}

			Maths::FVector3 VectorFrom(float const (&p_values)[3])
			{
				return Maths::FVector3(p_values[0], p_values[1], p_values[2]);
			}

			/// The one list. Adding a feature type means adding a line here and nothing else:
			// the document reads, FeatureOps::IsKnown and AllTypes() all come from it.
			const Entry kEntries[] =
			{
				{ "SketcherFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					// The sketch object is made by SketcherFeature's own constructor.
					return new SketcherFeature(n); } },
				{ "ExtrudeFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					auto* feature = new ExtrudeFeature(n, add);
					// The class leaves its direction to be set; the old default was +Z.
					feature->finalDir = gp_Vec(0.0, 0.0, 1.0);
					return feature; } },
				{ "RevolveFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					auto* feature = new RevolveFeature(n, add);
					// The class leaves its origin array uninitialised; it starts at the origin.
					ClearVector(feature->origin);
					return feature; } },
				{ "FilletFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					auto* feature = new FilletFeature(n);
					// The four handle vectors start at the origin, not at whatever was in memory.
					ClearVector(feature->origin1);
					ClearVector(feature->origin2);
					ClearVector(feature->dir1);
					ClearVector(feature->dir2);
					return feature; } },
				{ "ChamferFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					auto* feature = new ChamferFeature(n);
					ClearVector(feature->origin1);
					ClearVector(feature->origin2);
					ClearVector(feature->dir1);
					ClearVector(feature->dir2);
					return feature; } },
				{ "ThicknessFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					auto* feature = new ThicknessFeature(n);
					// The two raw arrays are uninitialised in the class; the old defaults were
					// +Z for the direction and the origin for the handle point.
					SetVector(feature->dir, 0.0f, 0.0f, 1.0f);
					ClearVector(feature->midPoint);
					return feature; } },
				{ "DatumLineFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new DatumLineFeature(n); } },
				{ "DatumPlaneFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new DatumPlaneFeature(n); } },
				{ "PipeFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					return new PipeFeature(n, add); } },
				{ "PolarPatternFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new PolarPatternFeature(n); } },
				{ "LinearPatternFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new LinearPatternFeature(n); } },
				{ "MirrorFeature", [](const std::string& n, const std::string&, int) -> Feature* {
					return new MirrorFeature(n); } },
				{ "LoftFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					return new LoftFeature(n, add); } },
				{ "HelixFeature", [](const std::string& n, const std::string&, int add) -> Feature* {
					return new HelixFeature(n, add); } },
				// A shape on its own: an imported one, or a primitive. It is a Feature3D so
				// FeatureTypeOf() answers "Feature3D" for it, and it takes the tag it was given.
				{ "Feature3D", [](const std::string& n, const std::string& tag, int) -> Feature* {
					return new Feature3D(n, tag); } },
			};

			Entry const* FindCreateEntry(std::string const& p_type)
			{
				for (Entry const& entry : kEntries) {
					if (p_type == entry.name) {
						return &entry;
					}
				}
				return nullptr;
			}
		}

		Feature* Create(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType)
		{
			Entry const* entry = FindCreateEntry(p_type);
			if (entry == nullptr) {
				return nullptr;
			}
			Feature* feature = entry->create(p_name, p_tag, p_addSubType);
			// The feature object is pure model data; the external bridge creates the entity
			// that owns it (name/tag row, parent under the body node, presentation, tree row).
			if (feature != nullptr) {
				FeatureEntity::Create(*feature);
			}
			return feature;
		}

		std::vector<const char*> AllTypes()
		{
			std::vector<const char*> types;
			types.reserve(std::size(kEntries));
			for (Entry const& entry : kEntries) {
				types.push_back(entry.name);
			}
			return types;
		}

		bool IsKnown(const std::string& p_type)
		{
			return FindCreateEntry(p_type) != nullptr;
		}

		bool IsType(Feature const& p_feature, const char* p_type)
		{
			const char* type = FeatureTypeOf(&p_feature);
			return type != nullptr && p_type != nullptr && std::strcmp(type, p_type) == 0;
		}

		bool IsToolSubtractive(Feature const& p_feature)
		{
			// The concrete class answers this itself (a pocket, a groove, a cut helix, and a
			// fillet/chamfer whose removed material was computed).
			return p_feature.isToolSubtractive();
		}

		bool Execute(Feature& p_feature)
		{
			// Modelling reads the pose of the features it is built on, and those poses are a
			// cache of the entities' transform rows: refresh them before building.
			FeatureEntity::SyncAllPoses();
			// The operation each type is lives in its own virtual execute().
			return p_feature.execute();
		}

		// ------------------------------------------------------------ datum plane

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

		// ---------------------------------------------------------------- fillet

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

		// --------------------------------------------------------------- chamfer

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

		// -------------------------------------------------------------- geometry

		gp_Vec ExtrudeDirection(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->finalDir;
			}
			return gp_Vec(0.0, 0.0, 1.0);
		}

		void SetExtrudeDirection(Feature& p_feature, const gp_Vec& p_direction)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->finalDir = p_direction;
			}
		}

		gp_Ax1 RevolveAxis(Feature const& p_feature)
		{
			if (auto const* revolve = dynamic_cast<RevolveFeature const*>(&p_feature)) {
				return revolve->axis;
			}
			return gp_Ax1();
		}

		void SetRevolveAxis(Feature& p_feature, const gp_Ax1& p_axis)
		{
			if (auto* revolve = dynamic_cast<RevolveFeature*>(&p_feature)) {
				revolve->axis = p_axis;
			}
		}

		gp_Ax1 PolarAxis(Feature const& p_feature)
		{
			if (auto const* polar = dynamic_cast<PolarPatternFeature const*>(&p_feature)) {
				return polar->axis;
			}
			return gp_Ax1();
		}

		void SetPolarAxis(Feature& p_feature, const gp_Ax1& p_axis)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				polar->axis = p_axis;
			}
		}

		gp_Ax2 MirrorPlane(Feature const& p_feature)
		{
			if (auto const* mirror = dynamic_cast<MirrorFeature const*>(&p_feature)) {
				return mirror->plane;
			}
			return gp_Ax2();
		}

		void SetMirrorPlane(Feature& p_feature, const gp_Ax2& p_plane)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				mirror->plane = p_plane;
			}
		}

		// -------------------------------------------------------- polar pattern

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
			return PolarAxisSketchNormal;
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

		bool PolarApplySketchAxis(Feature& p_feature, int p_axis)
		{
			if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature)) {
				return polar->applySketchAxis(p_axis);
			}
			return false;
		}

		// ------------------------------------------------------- linear pattern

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
			return LinearDirectionSketchX;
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
			return LinearDimensionExtent;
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
			return LinearDirectionSketchY;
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
			return LinearDimensionExtent;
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

		bool LinearApplySketchDirection(Feature& p_feature, int p_direction, int p_axis)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				return linear->applySketchDirection(p_direction, p_axis);
			}
			return false;
		}

		void SetLinearDirection(
			Feature& p_feature, int p_direction, const gp_Dir& p_direction_value)
		{
			if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature)) {
				if (p_direction == 2) {
					linear->direction2 = p_direction_value;
				}
				else {
					linear->direction = p_direction_value;
				}
			}
		}

		gp_Vec LinearDirection(Feature const& p_feature, int p_direction)
		{
			if (auto const* linear = dynamic_cast<LinearPatternFeature const*>(&p_feature)) {
				return p_direction == 2
					? gp_Vec(linear->direction2)
					: gp_Vec(linear->direction);
			}
			return p_direction == 2
				? gp_Vec(0.0, 1.0, 0.0)
				: gp_Vec(0.0, 0.0, 1.0);
		}

		// ------------------------------------------------------------------ pad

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

		Feature* ExtrudeUpToFaceFeature(Feature& p_feature)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				return extrude->upToFaceFeature;
			}
			return nullptr;
		}

		std::string ExtrudeUpToFaceReference(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->upToFaceRef;
			}
			return std::string();
		}

		std::vector<std::string> ExtrudeUpToFaceNames(Feature const& p_feature)
		{
			if (auto const* extrude = dynamic_cast<ExtrudeFeature const*>(&p_feature)) {
				return extrude->upToFaceNames;
			}
			return {};
		}

		void SetExtrudeUpToFaceTarget(
			Feature& p_feature,
			Feature* p_target,
			const std::string& p_reference,
			const std::vector<std::string>& p_names)
		{
			if (auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature)) {
				extrude->upToFaceFeature = p_target;
				extrude->upToFaceRef = p_reference;
				extrude->upToFaceNames = p_names;
				// The face snapshot belongs to the reference it was taken from; the next
				// execute() resolves the new one (and falls back to the length when there is
				// no reference, the way the old row-based operation did).
				extrude->upToFace = Part::TopoShape();
			}
		}

		void ApplyExtrudeUpToFace(
			Feature& p_feature,
			const Part::TopoShape& p_picked,
			Feature* p_target,
			const std::string& p_reference)
		{
			auto* extrude = dynamic_cast<ExtrudeFeature*>(&p_feature);
			if (extrude == nullptr) {
				return;
			}
			if (p_reference.empty()) {
				SetExtrudeUpToFaceTarget(p_feature, nullptr, std::string(), {});
				return;
			}
			// Records the picked face and resolves the reference once: the preview has a
			// face to extrude to, and the mapped names of the face are known.
			extrude->setUpToFaceReference(p_picked, p_target, p_reference);
		}

		// ---------------------------------------------------------------- helix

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

		Feature* HelixAxisFeature(Feature& p_feature)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				return helix->axisFeature;
			}
			return nullptr;
		}

		void SetHelixAxisFeature(Feature& p_feature, Feature* p_axis)
		{
			if (auto* helix = dynamic_cast<HelixFeature*>(&p_feature)) {
				helix->axisFeature = p_axis;
			}
		}

		// ---------------------------------------------------------------- pipe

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

		Feature* PipeSpine(Feature& p_feature)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				return pipe->spineFeature;
			}
			return nullptr;
		}

		void SetPipeSpine(Feature& p_feature, Feature* p_spine)
		{
			if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature)) {
				pipe->spineFeature = p_spine;
			}
		}

		// -------------------------------------------------------------- mirror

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
			return MirrorPlaneSketchNormal;
		}

		void SetMirrorPlaneType(Feature& p_feature, int p_plane_type)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				mirror->planeType = p_plane_type;
			}
		}

		bool MirrorApplySketchPlane(Feature& p_feature, int p_plane)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				return mirror->applySketchPlane(p_plane);
			}
			return false;
		}

		bool MirrorApplyPlaneFromFace(Feature& p_feature, const Part::TopoShape& p_face)
		{
			if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature)) {
				return mirror->applyPlaneFromFace(p_face);
			}
			return false;
		}

		// -------------------------------------------------------------- profile

		Part::TopoShape ProfileFace(Feature& p_feature)
		{
			FeatureEntity::SyncAllPoses();
			// Profile-based features are FeatureBaseProfile: the sketch-or-sub-shape lookup
			// lives in its getProfileFace().
			if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature)) {
				return profile->getProfileFace();
			}
			return Part::TopoShape();
		}

		Part::TopoShape BaseSolidShape(Feature& p_feature)
		{
			FeatureEntity::SyncAllPoses();
			// Walk down the base chain: the feature a pad/pocket/... is built on is normally the
			// body itself (a face of it was picked), and then the first step answers. When the
			// base is the profile sketch - a feature made from a sketch, which is how a sketch
			// drawn on a face is used - its shape is a face, and the body is what that sketch
			// sits on. Nothing below holds a solid for a first pad on a sketch on a datum plane,
			// and that is the empty answer (the pad is then its own shape).
			for (Feature* base = p_feature.getBaseFeature(); base != nullptr;
				base = base->getBaseFeature()) {
				Part::TopoShape shape = base->getWorldTopoShape();
				if (shape.isNull()) {
					continue;
				}
				if (shape.countSubShapes(TopAbs_SOLID) > 0) {
					return shape;
				}
			}
			return Part::TopoShape();
		}

		Feature* FeatureOfEntity(::Ecs::Entity p_entity)
		{
			return FeatureEntity::FeatureOfEntity(p_entity);
		}

		// --------------------------------------------------- pose, shape and name

		namespace
		{
			/// The scene's transform rows for a feature's entity, or nullptr when it has no scene
			/// or no entity.
			Ecs::TransformManager const* TransformRowsOf(Feature const& p_feature)
			{
				if (FeatureEntity::EntityOf(p_feature).isNull()) {
					return nullptr;
				}
				Ecs::Scene* scene = FeatureEntity::CurrentScene();
				if (scene == nullptr) {
					return nullptr;
				}
				return &scene->GetManagers().GetTransformManager();
			}

			bool TransformRowOf(
				Feature const& p_feature,
				Ecs::TransformManager const*& p_manager,
				Ecs::TransformManager::Instance& p_instance)
			{
				const ::Ecs::Entity entity = FeatureEntity::EntityOf(p_feature);
				p_manager = TransformRowsOf(p_feature);
				if (entity.isNull() || p_manager == nullptr
					|| !p_manager->HasComponent(entity)) {
					return false;
				}
				p_instance = p_manager->GetInstance(entity);
				return true;
			}
		}

		Maths::FMatrix4 FeatureLocalMatrix(Feature const& p_feature)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return Maths::FMatrix4();
			}
			return manager->GetLocalMatrix(instance);
		}

		Part::TopoShape const& FeatureShape(Feature const& p_feature)
		{
			// The committed shape is owned by the entity's CTopoShape row. The pending scratch
			// is only a fallback for a feature that has not been given an entity yet.
			if (Part::TopoShape const* shape = FeatureEntity::FindShape(p_feature))
			{
				return *shape;
			}
			return p_feature.GetPendingShape();
		}

		std::string FeatureName(Feature const& p_feature)
		{
			return p_feature.GetName();
		}

		std::string FeatureTag(Feature const& p_feature)
		{
			return p_feature.GetTag();
		}

		void SetFeatureName(Feature& p_feature, const std::string& p_name)
		{
			FeatureEntity::SetName(p_feature, p_name);
		}

		void SetFeatureTag(Feature& p_feature, const std::string& p_tag)
		{
			FeatureEntity::SetTag(p_feature, p_tag);
		}

		Core::ECS::Components::TopoShapeView* FeatureShapeHandle(Feature const& p_feature)
		{
			const ::Ecs::Entity entity = FeatureEntity::EntityOf(p_feature);
			if (entity.isNull()) {
				return nullptr;
			}
			return TopoShapePresentation::Instance().Find(entity);
		}

		void RefreshShapeDisplay(Feature& p_feature)
		{
			// Some panels call Execute() followed by a display refresh as their interactive
			// update. A standalone preview uses its own entity and does not come through here;
			// this path is the explicit commit to the feature entity's CTopoShape.
			FeatureEntity::CommitPendingShape(p_feature);
			FeatureEntity::RefreshPresentation(p_feature);
		}

		void FeatureLocalPose(
			Feature const& p_feature,
			Maths::FVector3& p_position,
			Maths::FQuaternion& p_rotation,
			Maths::FVector3& p_scale)
		{
			// The identity pose first, so a feature without a transform row answers with the same
			// thing an unattached actor did.
			p_position = Maths::FVector3(0.0f, 0.0f, 0.0f);
			p_rotation = Maths::FQuaternion();
			p_scale = Maths::FVector3(1.0f, 1.0f, 1.0f);
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return;
			}
			p_position = manager->GetLocalPosition(instance);
			p_rotation = manager->GetLocalRotation(instance);
			p_scale = manager->GetLocalScale(instance);
		}

		void SetFeatureLocalPose(
			Feature const& p_feature,
			const Maths::FVector3& p_position,
			const Maths::FQuaternion& p_rotation,
			const Maths::FVector3& p_scale)
		{
			const ::Ecs::Entity entity = FeatureEntity::EntityOf(p_feature);
			Ecs::Scene* scene = FeatureEntity::CurrentScene();
			if (entity.isNull() || scene == nullptr) {
				return;
			}
			Ecs::TransformManager& manager = scene->GetManagers().GetTransformManager();
			if (!manager.HasComponent(entity)) {
				return;
			}
			const Ecs::TransformManager::Instance instance =
				manager.GetInstance(entity);
			manager.SetLocalPosition(instance, p_position);
			manager.SetLocalRotation(instance, p_rotation);
			manager.SetLocalScale(instance, p_scale);
			// Keep the modelling cache in step with the entity row.
			FeatureEntity::SyncAllPoses();
		}

		Maths::FVector3 FeatureWorldPosition(Feature const& p_feature)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return Maths::FVector3(0.0f, 0.0f, 0.0f);
			}
			return manager->GetWorldPosition(instance);
		}

		Maths::FVector3 FeatureWorldAxis(Feature const& p_feature, int p_axis)
		{
			Ecs::TransformManager const* manager = nullptr;
			Ecs::TransformManager::Instance instance = 0;
			if (!TransformRowOf(p_feature, manager, instance)) {
				return p_axis == 1 ? Maths::FVector3(0.0f, 1.0f, 0.0f)
					: p_axis == 2 ? Maths::FVector3(1.0f, 0.0f, 0.0f)
					: Maths::FVector3(0.0f, 0.0f, 1.0f);
			}
			switch (p_axis) {
			case 1: return manager->GetWorldUp(instance);
			case 2: return manager->GetWorldRight(instance);
			default: return manager->GetWorldForward(instance);
			}
		}

		// --------------------------------------------------------------- sketch

		SketcherObj* SketcherObjectOf(Feature& p_feature)
		{
			// The sketch object belongs to the SketcherFeature itself; only a sketch has one.
			if (auto* sketch = dynamic_cast<SketcherFeature*>(&p_feature)) {
				return sketch->getSketcherObj();
			}
			return nullptr;
		}

		Feature* AsSketch(Feature* p_feature)
		{
			return dynamic_cast<SketcherFeature*>(p_feature) != nullptr
				? p_feature
				: nullptr;
		}

		SketcherObj* SketchObjectUnder(Feature& p_feature)
		{
			// A sketch is its own object; a profile-based feature reports the sketch its profile
			// link names.
			if (auto* sketch = dynamic_cast<SketcherFeature*>(&p_feature)) {
				return sketch->getSketcherObj();
			}
			if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature)) {
				if (SketcherFeature* sketch = profile->getProfile()) {
					return sketch->getSketcherObj();
				}
			}
			return nullptr;
		}

		void SetProfile(Feature& p_feature, Feature* p_profile)
		{
			if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature)) {
				profile->setProfile(dynamic_cast<SketcherFeature*>(p_profile));
			}
		}

		// -------------------------------------------------------------- revolve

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
	}
}
