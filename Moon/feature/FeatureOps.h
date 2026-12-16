#pragma once

// The operations of the feature system, as a facade over the restored Feature class hierarchy.
//
// A feature is its concrete class again (feature/Feature.h and the headers next to it): its
// parameters are public members of the class, and its behaviour is the virtual execute(). This
// namespace is the thin accessor/dispatch layer the rest of the editor talks to, so a task panel
// or the document can read and write a feature's parameters, links and shape without casting to
// the concrete class at every call site:
//
//   type string  <->  the feature it creates      (Create / AllTypes / IsKnown)
//   type string  <->  its concrete class           (IsType / FeatureTypeOf)
//   feature      -->  its operation                (Execute -> Feature::execute())
//   feature      -->  its parameters and links     (the per-type accessors below)
//
// FeatureTypeOf() answers the other direction - the type of a feature that exists - because a
// feature that is already built has to be written without being re-created first.
//
// Create() is the only place that knows the list of types in both directions; the accessors are
// implemented in FeatureOps.cpp by casting to the concrete class and reading its public
// members. A helper called with a feature of another type answers with the same default the
// old data-row accessors had.

#include <Ecs/Entity.h>
#include <Maths/FMatrix4.h>
#include <Maths/FQuaternion.h>
#include <Maths/FVector3.h>

#include "feature/DatumPlaneMode.h"
#include "feature/HelixMode.h"
#include "feature/PipeMode.h"

#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Vec.hxx>

#include <string>
#include <vector>

namespace Part
{
	class TopoShape;
}

namespace Core::ECS::Components
{
	class CTopoShape;
}

namespace MOON
{
	class Feature;
	class SketcherObj;

	namespace FeatureOps
	{
		/** Creates the feature a document names, or null when this build does not know the
		 * type.
		 *
		 * @param p_addSubType what the type takes as its "add or subtract" argument (a pad
		 * or a pocket, a loft or a loft cut, ...); the types that have no such notion ignore
		 * it, and p_tag is only used by the plain shape feature. */
		Feature* Create(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType);

		/// Every type this build can create, in one list.
		std::vector<const char*> AllTypes();

		/// Whether a document that names this type can be read back.
		bool IsKnown(const std::string& p_type);

		/** Whether a feature is of this type - the type of its concrete class.
		 *
		 * This is what a call site that used to dynamic_cast to a class uses: a document
		 * writer, a task panel, the tree. */
		bool IsType(Feature const& p_feature, const char* p_type);

		/** Whether the feature's material is taken away from the shape below rather than
		 * added to it - a pocket, a groove, a loft cut, a fillet that cut in.
		 *
		 * It asks the feature's own virtual isToolSubtractive(), so every consumer that
		 * holds a `Feature*` - a pattern asking whether its originals take material away, a
		 * transform building its copies - sees the answer the concrete type gives. */
		bool IsToolSubtractive(Feature const& p_feature);

		/// Runs the feature's operation: the feature's own virtual execute().
		///
		/// This is what a recompute, a document that is read back and a task panel's commit
		/// go through.
		bool Execute(Feature& p_feature);

		// ------------------------------------------------------------ datum plane
		//
		// The datum plane's nine parameters, read and written through the functions below;
		// the modes themselves are feature/DatumPlaneMode.h.

		DatumPlaneMapMode DatumPlaneMapModeOf(Feature const& p_feature);
		void SetDatumPlaneMapMode(Feature& p_feature, DatumPlaneMapMode p_map_mode);
		Maths::FVector3 DatumPlaneOffset(Feature const& p_feature);
		void SetDatumPlaneOffset(Feature& p_feature, const Maths::FVector3& p_offset);
		float DatumPlaneRotation(Feature const& p_feature);
		void SetDatumPlaneRotation(Feature& p_feature, float p_rotation);
		bool DatumPlaneAutomaticSize(Feature const& p_feature);
		void SetDatumPlaneAutomaticSize(Feature& p_feature, bool p_automatic_size);
		float DatumPlaneLength(Feature const& p_feature);
		void SetDatumPlaneLength(Feature& p_feature, float p_length);
		float DatumPlaneWidth(Feature const& p_feature);
		void SetDatumPlaneWidth(Feature& p_feature, float p_width);
		Maths::FVector3 DatumPlaneOrigin(Feature const& p_feature);
		void SetDatumPlaneOrigin(Feature& p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 DatumPlaneNormal(Feature const& p_feature);
		void SetDatumPlaneNormal(Feature& p_feature, const Maths::FVector3& p_normal);
		Maths::FVector3 DatumPlaneXAxis(Feature const& p_feature);
		void SetDatumPlaneXAxis(Feature& p_feature, const Maths::FVector3& p_x_axis);

		// ---------------------------------------------------------------- fillet
		//
		// The fillet's eight parameters, read and written through the functions below, which
		// the panels use as well.

		float FilletRadius(Feature const& p_feature);
		void SetFilletRadius(Feature& p_feature, float p_radius);
		float FilletLen(Feature const& p_feature);
		void SetFilletLen(Feature& p_feature, float p_len);
		bool FilletUseAllEdges(Feature const& p_feature);
		void SetFilletUseAllEdges(Feature& p_feature, bool p_use_all_edges);
		bool FilletToolSubtractive(Feature const& p_feature);
		void SetFilletToolSubtractive(Feature& p_feature, bool p_tool_subtractive);
		Maths::FVector3 FilletOrigin1(Feature const& p_feature);
		void SetFilletOrigin1(Feature& p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 FilletDir1(Feature const& p_feature);
		void SetFilletDir1(Feature& p_feature, const Maths::FVector3& p_dir);
		Maths::FVector3 FilletOrigin2(Feature const& p_feature);
		void SetFilletOrigin2(Feature& p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 FilletDir2(Feature const& p_feature);
		void SetFilletDir2(Feature& p_feature, const Maths::FVector3& p_dir);

		// --------------------------------------------------------------- chamfer
		//
		// The chamfer's twelve parameters, read and written through the functions below.

		int ChamferType(Feature const& p_feature);
		void SetChamferType(Feature& p_feature, int p_chamfer_type);
		float ChamferSize(Feature const& p_feature);
		void SetChamferSize(Feature& p_feature, float p_size);
		float ChamferSize2(Feature const& p_feature);
		void SetChamferSize2(Feature& p_feature, float p_size2);
		float ChamferAngle(Feature const& p_feature);
		void SetChamferAngle(Feature& p_feature, float p_angle);
		float ChamferLen(Feature const& p_feature);
		void SetChamferLen(Feature& p_feature, float p_len);
		bool ChamferFlipDirection(Feature const& p_feature);
		void SetChamferFlipDirection(Feature& p_feature, bool p_flip_direction);
		bool ChamferUseAllEdges(Feature const& p_feature);
		void SetChamferUseAllEdges(Feature& p_feature, bool p_use_all_edges);
		bool ChamferToolSubtractive(Feature const& p_feature);
		void SetChamferToolSubtractive(Feature& p_feature, bool p_tool_subtractive);
		Maths::FVector3 ChamferOrigin1(Feature const& p_feature);
		void SetChamferOrigin1(Feature& p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 ChamferDir1(Feature const& p_feature);
		void SetChamferDir1(Feature& p_feature, const Maths::FVector3& p_dir);
		Maths::FVector3 ChamferOrigin2(Feature const& p_feature);
		void SetChamferOrigin2(Feature& p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 ChamferDir2(Feature const& p_feature);
		void SetChamferDir2(Feature& p_feature, const Maths::FVector3& p_dir);

		// -------------------------------------------------------------- geometry
		//
		// What a type carries that is not a parameter: a direction, an axis or a plane, at
		// double precision. They live on the feature's own class and are read/written here.

		/// The direction a pad is extruded in (ExtrudeFeature::finalDir).
		gp_Vec ExtrudeDirection(Feature const& p_feature);
		void SetExtrudeDirection(Feature& p_feature, const gp_Vec& p_direction);
		/// The axis a revolve sweeps around (RevolveFeature::axis).
		gp_Ax1 RevolveAxis(Feature const& p_feature);
		void SetRevolveAxis(Feature& p_feature, const gp_Ax1& p_axis);
		/// The axis a circular pattern turns about (PolarPatternFeature::axis).
		gp_Ax1 PolarAxis(Feature const& p_feature);
		void SetPolarAxis(Feature& p_feature, const gp_Ax1& p_axis);
		/// The plane a mirror reflects across (MirrorFeature::plane).
		gp_Ax2 MirrorPlane(Feature const& p_feature);
		void SetMirrorPlane(Feature& p_feature, const gp_Ax2& p_plane);

		// Where a circular pattern's axis comes from - the four numbers a document stores
		// (PolarPatternFeature::AxisType).
		constexpr int PolarAxisSketchX = 0;      ///< the X axis of the sketch
		constexpr int PolarAxisSketchY = 1;      ///< its Y axis
		constexpr int PolarAxisSketchNormal = 2; ///< its normal (the default)
		constexpr int PolarAxisPickedEdge = 3;   ///< an edge picked on the shape below

		/// The circular pattern: repeats the material of its originals around an axis.
		int PolarMode(Feature const& p_feature);
		void SetPolarMode(Feature& p_feature, int p_mode);
		int PolarAxisType(Feature const& p_feature);
		void SetPolarAxisType(Feature& p_feature, int p_axis_type);
		int PolarOccurrences(Feature const& p_feature);
		void SetPolarOccurrences(Feature& p_feature, int p_occurrences);
		float PolarAngle(Feature const& p_feature);
		void SetPolarAngle(Feature& p_feature, float p_angle);
		bool PolarReverse(Feature const& p_feature);
		void SetPolarReverse(Feature& p_feature, bool p_reverse);
		/** Puts the axis on one of the axes of the sketch the shape below was built from.
		 * @return false when there is no such sketch, which leaves the axis as it was. */
		bool PolarApplySketchAxis(Feature& p_feature, int p_axis);

		// Where a linear pattern's directions come from - the four numbers a document stores
		// (LinearPatternFeature::DirectionType).
		constexpr int LinearDirectionSketchX = 0;      ///< the X axis of the sketch
		constexpr int LinearDirectionSketchY = 1;      ///< its Y axis
		constexpr int LinearDirectionSketchNormal = 2; ///< its normal (the default)
		constexpr int LinearDirectionPickedEdge = 3;   ///< an edge picked on the shape below

		/// How a pattern's length is read: the step between instances, or the whole extent.
		constexpr int LinearDimensionExtent = 0;
		constexpr int LinearDimensionSpacing = 1;

		/// The linear pattern: repeats its originals along one or two directions.
		int LinearMode(Feature const& p_feature);
		void SetLinearMode(Feature& p_feature, int p_mode);
		int LinearDirectionType(Feature const& p_feature);
		void SetLinearDirectionType(Feature& p_feature, int p_direction_type);
		int LinearDimensionMode(Feature const& p_feature);
		void SetLinearDimensionMode(Feature& p_feature, int p_dimension_mode);
		int LinearOccurrences(Feature const& p_feature);
		void SetLinearOccurrences(Feature& p_feature, int p_occurrences);
		float LinearLength(Feature const& p_feature);
		void SetLinearLength(Feature& p_feature, float p_length);
		bool LinearReverse(Feature const& p_feature);
		void SetLinearReverse(Feature& p_feature, bool p_reverse);
		// The same six for the second direction (the "2" members the document writes).
		int LinearDirectionType2(Feature const& p_feature);
		void SetLinearDirectionType2(Feature& p_feature, int p_direction_type2);
		int LinearDimensionMode2(Feature const& p_feature);
		void SetLinearDimensionMode2(Feature& p_feature, int p_dimension_mode2);
		int LinearOccurrences2(Feature const& p_feature);
		void SetLinearOccurrences2(Feature& p_feature, int p_occurrences2);
		float LinearLength2(Feature const& p_feature);
		void SetLinearLength2(Feature& p_feature, float p_length2);
		bool LinearReverse2(Feature const& p_feature);
		void SetLinearReverse2(Feature& p_feature, bool p_reverse2);
		/** Puts one of the two directions on an axis of the sketch the shape below was built
		 * from. p_direction is 1 or 2.
		 * @return false when there is no such sketch, which leaves it as it was. */
		bool LinearApplySketchDirection(Feature& p_feature, int p_direction, int p_axis);
		/// One of the two directions itself, for the case where an edge of the body was picked
		/// instead of one of the sketch's axes. p_direction is 1 or 2.
		void SetLinearDirection(Feature& p_feature, int p_direction, const gp_Dir& p_direction_value);
		gp_Vec LinearDirection(Feature const& p_feature, int p_direction);

		// ------------------------------------------------------------------ pad
		//
		// The pad: extrudes a profile along its direction. Seven parameters read and written
		// through the functions below; the direction is the geometry helper above and the
		// "up to face" reference is kept on ExtrudeFeature itself.

		float ExtrudeLengthForward(Feature const& p_feature);
		void SetExtrudeLengthForward(Feature& p_feature, float p_length);
		double ExtrudeAngleForward(Feature const& p_feature);
		void SetExtrudeAngleForward(Feature& p_feature, double p_angle);
		double ExtrudeLengthRev(Feature const& p_feature);
		void SetExtrudeLengthRev(Feature& p_feature, double p_length);
		double ExtrudeAngleRev(Feature const& p_feature);
		void SetExtrudeAngleRev(Feature& p_feature, double p_angle);
		/// 0 forward, 1 reversed, 2 both ways, 3 symmetric.
		int ExtrudeDirType(Feature const& p_feature);
		void SetExtrudeDirType(Feature& p_feature, int p_dir_type);
		/// 0 length, 1 through all, 2 up to face.
		int ExtrudeTypeOf(Feature const& p_feature);
		void SetExtrudeTypeOf(Feature& p_feature, int p_extrude_type);
		/// 0 adds material (pad), 1 takes it away (pocket).
		int ExtrudeAddSubType(Feature const& p_feature);
		void SetExtrudeAddSubType(Feature& p_feature, int p_add_sub_type);
		Feature* ExtrudeUpToFaceFeature(Feature& p_feature);
		std::string ExtrudeUpToFaceReference(Feature const& p_feature);
		std::vector<std::string> ExtrudeUpToFaceNames(Feature const& p_feature);
		void SetExtrudeUpToFaceTarget(
			Feature& p_feature,
			Feature* p_target,
			const std::string& p_reference,
			const std::vector<std::string>& p_names);
		/** Records a picked face and resolves it once, so the preview can be built right away
		 * and the mapped names of the face are known - which is what makes the reference
		 * survive a recompute and a save. */
		void ApplyExtrudeUpToFace(
			Feature& p_feature,
			const Part::TopoShape& p_picked,
			Feature* p_target,
			const std::string& p_reference);

		// ---------------------------------------------------------------- helix
		//
		// The helix: sweeps a profile along a spiral. Twelve parameters, the modes from
		// feature/HelixMode.h, and the line its axis may come from on HelixFeature itself.

		int HelixAddSubType(Feature const& p_feature);
		void SetHelixAddSubType(Feature& p_feature, int p_add_sub_type);
		HelixMode HelixModeOf(Feature const& p_feature);
		void SetHelixMode(Feature& p_feature, HelixMode p_mode);
		HelixAxisMode HelixAxisModeOf(Feature const& p_feature);
		void SetHelixAxisMode(Feature& p_feature, HelixAxisMode p_axis_mode);
		double HelixPitch(Feature const& p_feature);
		void SetHelixPitch(Feature& p_feature, double p_pitch);
		double HelixHeight(Feature const& p_feature);
		void SetHelixHeight(Feature& p_feature, double p_height);
		double HelixTurns(Feature const& p_feature);
		void SetHelixTurns(Feature& p_feature, double p_turns);
		double HelixAngle(Feature const& p_feature);
		void SetHelixAngle(Feature& p_feature, double p_angle);
		double HelixGrowth(Feature const& p_feature);
		void SetHelixGrowth(Feature& p_feature, double p_growth);
		bool HelixLeftHanded(Feature const& p_feature);
		void SetHelixLeftHanded(Feature& p_feature, bool p_left_handed);
		bool HelixReversed(Feature const& p_feature);
		void SetHelixReversed(Feature& p_feature, bool p_reversed);
		/// Where the axis ended up when the feature was last built: what the panel shows and
		/// what a document writes, so a helix comes back on the same axis.
		Maths::FVector3 HelixAxisBase(Feature const& p_feature);
		void SetHelixAxisBase(Feature& p_feature, const Maths::FVector3& p_axis_base);
		Maths::FVector3 HelixAxisDirection(Feature const& p_feature);
		void SetHelixAxisDirection(Feature& p_feature, const Maths::FVector3& p_axis_direction);
		/// The line the axis comes from (nullptr when there is none).
		Feature* HelixAxisFeature(Feature& p_feature);
		void SetHelixAxisFeature(Feature& p_feature, Feature* p_axis);

		// ---------------------------------------------------------------- pipe
		//
		// The pipe (additive or subtractive): sweeps a profile along a path. Four parameters,
		// the modes from feature/PipeMode.h, and the path on PipeFeature itself.

		int PipeAddSubType(Feature const& p_feature);
		void SetPipeAddSubType(Feature& p_feature, int p_add_sub_type);
		PipeMode PipeModeOf(Feature const& p_feature);
		void SetPipeMode(Feature& p_feature, PipeMode p_mode);
		PipeTransition PipeTransitionOf(Feature const& p_feature);
		void SetPipeTransition(Feature& p_feature, PipeTransition p_transition);
		Maths::FVector3 PipeBinormal(Feature const& p_feature);
		void SetPipeBinormal(Feature& p_feature, const Maths::FVector3& p_binormal);
		/// The feature the path lives in (nullptr when there is none).
		Feature* PipeSpine(Feature& p_feature);
		void SetPipeSpine(Feature& p_feature, Feature* p_spine);

		// Where a mirror's plane comes from - the four numbers a document stores
		// (MirrorFeature::PlaneType).
		constexpr int MirrorPlaneSketchNormal = 0;  ///< the plane of the sketch itself
		constexpr int MirrorPlaneSketchX = 1;       ///< the plane that holds its X axis
		constexpr int MirrorPlaneSketchY = 2;       ///< the plane that holds its Y axis
		constexpr int MirrorPlanePickedFace = 3;    ///< a planar face picked below

		/// The mirror: reflects the material of its originals (or the shape below) and keeps
		/// both. The plane lives on MirrorFeature, at double precision.
		int MirrorMode(Feature const& p_feature);
		void SetMirrorMode(Feature& p_feature, int p_mode);
		int MirrorPlaneType(Feature const& p_feature);
		void SetMirrorPlaneType(Feature& p_feature, int p_plane_type);
		/** Puts the plane on one of the planes of the sketch the shape below was built from.
		 * @return false when there is no such sketch, which leaves the plane as it was. */
		bool MirrorApplySketchPlane(Feature& p_feature, int p_plane);
		/** Takes the plane from a planar face.
		 * @return false when the face is missing or is not planar. */
		bool MirrorApplyPlaneFromFace(Feature& p_feature, const Part::TopoShape& p_face);

		// -------------------------------------------------------------- profile
		//
		// The profile-based features share the profile link and the base-solid walk; the
		// restored base class owns them (FeatureBaseProfile).

		/** The face a profile-based feature is built from: the sketch named by the profile
		 * link, with its pose applied.
		 *
		 * A task panel needs it before the feature is built (to place its handle on the
		 * centre of the profile). */
		Part::TopoShape ProfileFace(Feature& p_feature);
		/** The solid a profile-based feature is built on: the first shape down the base chain
		 * that holds a solid.
		 *
		 * A pad or a pocket made from a sketch has the sketch as its base (the sketch is its
		 * profile), and a sketch's shape is the face its wires made - not material. The body
		 * the sketch was drawn on is further down the chain (the sketch's own base), and that
		 * is what the boolean needs. A base that holds a solid answers immediately, so the
		 * common case - a feature built on a picked face of the body - does not walk at all.
		 * @return an empty shape when no feature below holds a solid (a first pad on a sketch
		 *         that was drawn on a datum plane, say). */
		Part::TopoShape BaseSolidShape(Feature& p_feature);

		/// The feature a scene entity is, in any body - nullptr when it is not one.
		Feature* FeatureOfEntity(::Ecs::Entity p_entity);

		// ---- the pose of a feature, read from its entity -------------------------------
		// The transform rows live in the scene's Ecs::TransformManager, keyed by entity, so a
		// feature's pose does not need an editor object at all.
		/// The feature's local matrix; identity when it has no scene or no transform row.
		Maths::FMatrix4 FeatureLocalMatrix(Feature const& p_feature);

		// ---- and the shape and the name, the same way ---------------------------------
		// The shape lives on the feature's entity (its CTopoShape handle / TopoShapeManager
		// row), and the name and tag in Ecs::EntityInfoManager.
		/** The feature's shape, read by its entity.
		 *
		 * This is the call site's replacement for the actor-side accessor (TopoActor::
		 * GetTopoShape): while the feature is in a scene it hands back the row that
		 * accessor resolved to, so swapping the two is behaviour-preserving. A feature that
		 * is out of the scene has no row, and the answer then is the staging copy its
		 * CTopoShape keeps (core/component/CTopoShape.h), which is what the actor-side
		 * accessor returned as well. When neither exists the row is made, empty, on demand. */
		Part::TopoShape& FeatureShape(Feature& p_feature);
		/// The feature's editor-facing name and tag, read by its entity.
		std::string FeatureName(Feature const& p_feature);
		std::string FeatureTag(Feature const& p_feature);
		/** Writes the feature's editor-facing name and tag.
		 *
		 * The write side of the two above, and a call site's replacement for Actor::SetName /
		 * SetTag: it writes the same row - the scene's Ecs::EntityInfoManager, keyed by the
		 * entity, which is what the tree shows and what a document saves. A feature that is out
		 * of the scene has no row there. */
		void SetFeatureName(Feature& p_feature, const std::string& p_name);
		void SetFeatureTag(Feature& p_feature, const std::string& p_tag);
		/** The render handle of the feature's entity: the CTopoShape that draws and picks it.
		 *
		 * That component belongs to the entity, not to a class. So this is the by-entity form
		 * of the `GetComponent<CTopoShape>()` calls, and the call sites that write a shape into
		 * the feature - a task panel does that on every preview - ask for the handle here
		 * instead of reaching for the actor. nullptr when the entity is not in a scene.
		 *
		 * Do not call this to read the shape: that is FeatureShape, which answers with the row
		 * or its staging copy even for a feature that is out of the scene. */
		Core::ECS::Components::CTopoShape* FeatureShapeHandle(Feature const& p_feature);
		/** Rebuilds the meshes the shape is drawn with - what a panel calls after it wrote a new
		 * shape into the feature, so the change reaches the screen. Does nothing when the entity
		 * has no render handle. */
		void RefreshShapeDisplay(Feature const& p_feature);
		/// The feature's world-space origin, and its world axes (0 forward, 1 up, 2 right).
		Maths::FVector3 FeatureWorldPosition(Feature const& p_feature);
		Maths::FVector3 FeatureWorldAxis(Feature const& p_feature, int p_axis);
		/** The feature's pose inside its body: the entity's transform row, read in one go.
		 *
		 * This is what a document writes as <Pose> and what the property panel edits. A feature
		 * that has no transform row answers with the identity pose - no actor is involved. */
		void FeatureLocalPose(
			Feature const& p_feature,
			Maths::FVector3& p_position,
			Maths::FQuaternion& p_rotation,
			Maths::FVector3& p_scale);
		/// Writes that pose back into the entity's transform row (no-op without a row).
		void SetFeatureLocalPose(
			Feature const& p_feature,
			const Maths::FVector3& p_position,
			const Maths::FQuaternion& p_rotation,
			const Maths::FVector3& p_scale);

		// --------------------------------------------------------------- sketch
		/** The sketch object of a sketch feature (SketcherFeature::getSketcherObj()).
		 *
		 * nullptr for a feature that is not a sketch. This is the accessor the code that used
		 * to hold a SketcherFeature* moves to: the object is the geometry the sketch feature
		 * owns. */
		SketcherObj* SketcherObjectOf(Feature& p_feature);
		/** p_feature when it is a sketch, nullptr otherwise. The panels that used to write
		 * `dynamic_cast<SketcherFeature*>(ViewTool::getSelectedFeature())` use this. */
		Feature* AsSketch(Feature* p_feature);
		/** The feature's sketch object, whatever kind of feature it is: a sketch is itself, and
		 * a feature built from one reports the sketch it was built from (the profile link). */
		SketcherObj* SketchObjectUnder(Feature& p_feature);
		/// Sets the profile link of a profile-based feature.
		void SetProfile(Feature& p_feature, Feature* p_profile);

		// -------------------------------------------------------------- revolve
		//
		// The revolve: sweeps the profile around an axis (a groove sweeps it away).

		float RevolveAngle(Feature const& p_feature);
		void SetRevolveAngle(Feature& p_feature, float p_angle);
		int RevolveAddSubType(Feature const& p_feature);
		void SetRevolveAddSubType(Feature& p_feature, int p_add_sub_type);
		int RevolveAxisType(Feature const& p_feature);
		void SetRevolveAxisType(Feature& p_feature, int p_axis_type);
		bool RevolveReverse(Feature const& p_feature);
		void SetRevolveReverse(Feature& p_feature, bool p_reverse);
		Maths::FVector3 RevolveOrigin(Feature const& p_feature);
		void SetRevolveOrigin(Feature& p_feature, const Maths::FVector3& p_origin);
	}
}
