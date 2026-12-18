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
// Create() is the only place that knows the list of types in both directions. The accessors
// take a FeatureRef (a handle to the backend-owned model) and record a command; their tables
// live in FeatureParameters.cpp and run on the geometry backend. Type queries read immutable
// metadata from FeatureStore. Shape, pose, name/tag, link and apply operations are commands
// too. The sketch editing object (geometry, constraints, GCS) lives on the business side;
// the feature system only receives the sketch's final TopoShape through SetSketchResult.

#include <Ecs/Entity.h>
#include "core/geometry/GeometryHandles.h"
#include "feature/FeatureRef.h"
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

	namespace FeatureOps
	{
		using Geometry::GeometryResultHandle;

		/** Creates the feature a document names, or an empty reference when this build does
		 * not know the type. The backend constructs and owns the model object and allocates
		 * its handle; this editor-side entry attaches it to the active body and creates its
		 * entity, returning the handle the editor keeps from then on.
		 *
		 * @param p_addSubType what the type takes as its "add or subtract" argument (a pad
		 * or a pocket, a loft or a loft cut, ...); the types that have no such notion ignore
		 * it, and p_tag is only used by the plain shape feature. */
		FeatureRef Create(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType);

		/** Backend-side factory used by the CreateFeature command: constructs the concrete
		 * Feature object (no body, entity or handle attached yet) and hands it to the
		 * FeatureStore. Not for editor-side use; call Create() there. */
		Feature* ConstructFeature(
			const std::string& p_type,
			const std::string& p_name,
			const std::string& p_tag,
			int p_addSubType);

		// ---- base feature state ----------------------------------------------------------
		// Sub-shape references, their mapped names and the feature this one is built on.
		std::vector<std::string> SubValues(FeatureRef p_feature);
		void SetSubValues(FeatureRef p_feature, const std::vector<std::string>& p_values);
		std::vector<std::vector<std::string>> ReferenceNames(FeatureRef p_feature);
		void SetReferenceNames(
			FeatureRef p_feature,
			const std::vector<std::vector<std::string>>& p_names);
		FeatureRef BaseFeature(FeatureRef p_feature);
		void SetBaseFeature(FeatureRef p_feature, FeatureRef p_base);

		/// Every type this build can create, in one list.
		std::vector<const char*> AllTypes();

		/// Whether a document that names this type can be read back.
		bool IsKnown(const std::string& p_type);

		/// The type name of a feature handle ("ExtrudeFeature", ...); empty when unknown.
		std::string FeatureType(FeatureRef p_feature);

		/** Whether a feature is of this type - the type of its concrete class.
		 *
		 * This is what a call site that used to dynamic_cast to a class uses: a document
		 * writer, a task panel, the tree. */
		bool IsType(FeatureRef p_feature, const char* p_type);

		/** Whether the feature's material is taken away from the shape below rather than
		 * added to it - a pocket, a groove, a loft cut, a fillet that cut in.
		 *
		 * It asks the feature's own virtual isToolSubtractive(), so every consumer that
		 * holds a `Feature*` - a pattern asking whether its originals take material away, a
		 * transform building its copies - sees the answer the concrete type gives. */
		bool IsToolSubtractive(FeatureRef p_feature);

		/// Runs the feature's operation only: the feature's own virtual execute().
		///
		/// Used by previews, cancel/restore paths and adaptive retry loops. A commit goes
		/// through the composable chain helpers below (ExecuteAndMakeDone / MakeDone etc.).
		bool Execute(FeatureRef p_feature);

		// ---- composable feature chain commands -------------------------------------------
		//
		// The feature chain is built from pieces so callers can choose how much of it they
		// need: execute only, refine only, commit only, or execute + refine + dependency
		// rebuild + commit. The recording variants return a GeometryResultHandle immediately
		// (S/R) and never wait; the bool helpers are the explicit blocking bridge for callers
		// that still need the result before returning to the editor.

		/** Records execute() only. */
		GeometryResultHandle ExecuteCommand(FeatureRef p_feature);
		/** Records refineResultShape() only. */
		GeometryResultHandle RefineCommand(FeatureRef p_feature);
		/** Records commit only: marks the shape changed and hands the committed shape + commit
		 * token to the geometry backend's commit handler. */
		GeometryResultHandle CommitCommand(FeatureRef p_feature);
		/** Records execute + refine + commit as one backend command. */
		GeometryResultHandle ExecuteRefineCommitCommand(FeatureRef p_feature);
		/** Records refine + commit + rebuilding the body's dependent features. */
		GeometryResultHandle MakeDoneCommand(FeatureRef p_feature);
		/** Records execute + refine + commit + rebuilding the body's dependent features. */
		GeometryResultHandle ExecuteAndMakeDoneCommand(FeatureRef p_feature);
		/** Records rebuilding the body's dependent features only. */
		GeometryResultHandle RebuildDependentsCommand(FeatureRef p_feature);
		/** Fire-and-forget commit helpers for UI panels whose OK action has nothing left
		 * to do with the result: the command chain is recorded on the geometry FIFO and
		 * the final result handle is released instead of waited for. */
		void MakeDoneAsync(FeatureRef p_feature);
		void ExecuteAndMakeDoneAsync(FeatureRef p_feature);

		/** Blocking bridges for the commands above. */
		bool ExecuteRefineCommit(FeatureRef p_feature);
		bool MakeDone(FeatureRef p_feature);
		/** Refines the feature's current shape only (no commit); blocking bridge. */
		bool Refine(FeatureRef p_feature);
		bool ExecuteAndMakeDone(FeatureRef p_feature);
		bool RebuildDependents(FeatureRef p_feature);
		/** Fire-and-forget execute/refine for UI paths that only need the shape refreshed
		 * afterwards (cancel/restore): record the command and release its result. */
		void ExecuteAsync(FeatureRef p_feature);
		void RefineAsync(FeatureRef p_feature);

		// ------------------------------------------------------------ datum plane
		//
		// The datum plane's nine parameters, read and written through the functions below;
		// the modes themselves are feature/DatumPlaneMode.h.

		DatumPlaneMapMode DatumPlaneMapModeOf(FeatureRef p_feature);
		void SetDatumPlaneMapMode(FeatureRef p_feature, DatumPlaneMapMode p_map_mode);
		Maths::FVector3 DatumPlaneOffset(FeatureRef p_feature);
		void SetDatumPlaneOffset(FeatureRef p_feature, const Maths::FVector3& p_offset);
		float DatumPlaneRotation(FeatureRef p_feature);
		void SetDatumPlaneRotation(FeatureRef p_feature, float p_rotation);
		bool DatumPlaneAutomaticSize(FeatureRef p_feature);
		void SetDatumPlaneAutomaticSize(FeatureRef p_feature, bool p_automatic_size);
		float DatumPlaneLength(FeatureRef p_feature);
		void SetDatumPlaneLength(FeatureRef p_feature, float p_length);
		float DatumPlaneWidth(FeatureRef p_feature);
		void SetDatumPlaneWidth(FeatureRef p_feature, float p_width);
		Maths::FVector3 DatumPlaneOrigin(FeatureRef p_feature);
		void SetDatumPlaneOrigin(FeatureRef p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 DatumPlaneNormal(FeatureRef p_feature);
		void SetDatumPlaneNormal(FeatureRef p_feature, const Maths::FVector3& p_normal);
		Maths::FVector3 DatumPlaneXAxis(FeatureRef p_feature);
		void SetDatumPlaneXAxis(FeatureRef p_feature, const Maths::FVector3& p_x_axis);

		// ---------------------------------------------------------------- fillet
		//
		// The fillet's eight parameters, read and written through the functions below, which
		// the panels use as well.

		float FilletRadius(FeatureRef p_feature);
		void SetFilletRadius(FeatureRef p_feature, float p_radius);
		float FilletLen(FeatureRef p_feature);
		void SetFilletLen(FeatureRef p_feature, float p_len);
		bool FilletUseAllEdges(FeatureRef p_feature);
		void SetFilletUseAllEdges(FeatureRef p_feature, bool p_use_all_edges);
		bool FilletToolSubtractive(FeatureRef p_feature);
		void SetFilletToolSubtractive(FeatureRef p_feature, bool p_tool_subtractive);
		Maths::FVector3 FilletOrigin1(FeatureRef p_feature);
		void SetFilletOrigin1(FeatureRef p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 FilletDir1(FeatureRef p_feature);
		void SetFilletDir1(FeatureRef p_feature, const Maths::FVector3& p_dir);
		Maths::FVector3 FilletOrigin2(FeatureRef p_feature);
		void SetFilletOrigin2(FeatureRef p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 FilletDir2(FeatureRef p_feature);
		void SetFilletDir2(FeatureRef p_feature, const Maths::FVector3& p_dir);

		// --------------------------------------------------------------- chamfer
		//
		// The chamfer's twelve parameters, read and written through the functions below.

		int ChamferType(FeatureRef p_feature);
		void SetChamferType(FeatureRef p_feature, int p_chamfer_type);
		float ChamferSize(FeatureRef p_feature);
		void SetChamferSize(FeatureRef p_feature, float p_size);
		float ChamferSize2(FeatureRef p_feature);
		void SetChamferSize2(FeatureRef p_feature, float p_size2);
		float ChamferAngle(FeatureRef p_feature);
		void SetChamferAngle(FeatureRef p_feature, float p_angle);
		float ChamferLen(FeatureRef p_feature);
		void SetChamferLen(FeatureRef p_feature, float p_len);
		bool ChamferFlipDirection(FeatureRef p_feature);
		void SetChamferFlipDirection(FeatureRef p_feature, bool p_flip_direction);
		bool ChamferUseAllEdges(FeatureRef p_feature);
		void SetChamferUseAllEdges(FeatureRef p_feature, bool p_use_all_edges);
		bool ChamferToolSubtractive(FeatureRef p_feature);
		void SetChamferToolSubtractive(FeatureRef p_feature, bool p_tool_subtractive);
		Maths::FVector3 ChamferOrigin1(FeatureRef p_feature);
		void SetChamferOrigin1(FeatureRef p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 ChamferDir1(FeatureRef p_feature);
		void SetChamferDir1(FeatureRef p_feature, const Maths::FVector3& p_dir);
		Maths::FVector3 ChamferOrigin2(FeatureRef p_feature);
		void SetChamferOrigin2(FeatureRef p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 ChamferDir2(FeatureRef p_feature);
		void SetChamferDir2(FeatureRef p_feature, const Maths::FVector3& p_dir);

		// -------------------------------------------------------------- geometry
		//
		// What a type carries that is not a parameter: a direction, an axis or a plane, at
		// double precision. They live on the feature's own class and are read/written here.

		/// The direction a pad is extruded in (ExtrudeFeature::finalDir).
		gp_Vec ExtrudeDirection(FeatureRef p_feature);
		void SetExtrudeDirection(FeatureRef p_feature, const gp_Vec& p_direction);
		/// The axis a revolve sweeps around (RevolveFeature::axis).
		gp_Ax1 RevolveAxis(FeatureRef p_feature);
		void SetRevolveAxis(FeatureRef p_feature, const gp_Ax1& p_axis);
		/// The axis a circular pattern turns about (PolarPatternFeature::axis).
		gp_Ax1 PolarAxis(FeatureRef p_feature);
		void SetPolarAxis(FeatureRef p_feature, const gp_Ax1& p_axis);
		/// The plane a mirror reflects across (MirrorFeature::plane).
		gp_Ax2 MirrorPlane(FeatureRef p_feature);
		void SetMirrorPlane(FeatureRef p_feature, const gp_Ax2& p_plane);

		// ------------------------------------------------------------ datum line
		//
		// A datum line's three parameters: where it starts, which way it runs and how
		// long it is.
		Maths::FVector3 DatumLineOrigin(FeatureRef p_feature);
		void SetDatumLineOrigin(FeatureRef p_feature, const Maths::FVector3& p_origin);
		Maths::FVector3 DatumLineDirection(FeatureRef p_feature);
		void SetDatumLineDirection(FeatureRef p_feature, const Maths::FVector3& p_direction);
		float DatumLineLength(FeatureRef p_feature);
		void SetDatumLineLength(FeatureRef p_feature, float p_length);

		// ---------------------------------------------------------------- thickness
		//
		// The thickness panel's eight values.
		float ThicknessValue(FeatureRef p_feature);
		void SetThicknessValue(FeatureRef p_feature, float p_value);
		float ThicknessScale(FeatureRef p_feature);
		void SetThicknessScale(FeatureRef p_feature, float p_scale);
		int ThicknessMode(FeatureRef p_feature);
		void SetThicknessMode(FeatureRef p_feature, int p_mode);
		int ThicknessJoinType(FeatureRef p_feature);
		void SetThicknessJoinType(FeatureRef p_feature, int p_join_type);
		bool ThicknessReverse(FeatureRef p_feature);
		void SetThicknessReverse(FeatureRef p_feature, bool p_reverse);
		bool ThicknessIntersection(FeatureRef p_feature);
		void SetThicknessIntersection(FeatureRef p_feature, bool p_intersection);
		Maths::FVector3 ThicknessDir(FeatureRef p_feature);
		void SetThicknessDir(FeatureRef p_feature, const Maths::FVector3& p_dir);
		Maths::FVector3 ThicknessMidPoint(FeatureRef p_feature);
		void SetThicknessMidPoint(FeatureRef p_feature, const Maths::FVector3& p_mid_point);

		// ------------------------------------------------------------------ loft
		int LoftAddSubType(FeatureRef p_feature);
		void SetLoftAddSubType(FeatureRef p_feature, int p_add_sub_type);
		bool LoftRuled(FeatureRef p_feature);
		void SetLoftRuled(FeatureRef p_feature, bool p_ruled);
		bool LoftClosed(FeatureRef p_feature);
		void SetLoftClosed(FeatureRef p_feature, bool p_closed);

		// Where a circular pattern's axis comes from - the four numbers a document stores
		// (PolarPatternFeature::AxisType).
		constexpr int PolarAxisSketchX = 0;      ///< the X axis of the sketch
		constexpr int PolarAxisSketchY = 1;      ///< its Y axis
		constexpr int PolarAxisSketchNormal = 2; ///< its normal (the default)
		constexpr int PolarAxisPickedEdge = 3;   ///< an edge picked on the shape below

		/// The circular pattern: repeats the material of its originals around an axis.
		int PolarMode(FeatureRef p_feature);
		void SetPolarMode(FeatureRef p_feature, int p_mode);
		int PolarAxisType(FeatureRef p_feature);
		void SetPolarAxisType(FeatureRef p_feature, int p_axis_type);
		int PolarOccurrences(FeatureRef p_feature);
		void SetPolarOccurrences(FeatureRef p_feature, int p_occurrences);
		float PolarAngle(FeatureRef p_feature);
		void SetPolarAngle(FeatureRef p_feature, float p_angle);
		bool PolarReverse(FeatureRef p_feature);
		void SetPolarReverse(FeatureRef p_feature, bool p_reverse);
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
		int LinearMode(FeatureRef p_feature);
		void SetLinearMode(FeatureRef p_feature, int p_mode);
		int LinearDirectionType(FeatureRef p_feature);
		void SetLinearDirectionType(FeatureRef p_feature, int p_direction_type);
		int LinearDimensionMode(FeatureRef p_feature);
		void SetLinearDimensionMode(FeatureRef p_feature, int p_dimension_mode);
		int LinearOccurrences(FeatureRef p_feature);
		void SetLinearOccurrences(FeatureRef p_feature, int p_occurrences);
		float LinearLength(FeatureRef p_feature);
		void SetLinearLength(FeatureRef p_feature, float p_length);
		bool LinearReverse(FeatureRef p_feature);
		void SetLinearReverse(FeatureRef p_feature, bool p_reverse);
		// The same six for the second direction (the "2" members the document writes).
		int LinearDirectionType2(FeatureRef p_feature);
		void SetLinearDirectionType2(FeatureRef p_feature, int p_direction_type2);
		int LinearDimensionMode2(FeatureRef p_feature);
		void SetLinearDimensionMode2(FeatureRef p_feature, int p_dimension_mode2);
		int LinearOccurrences2(FeatureRef p_feature);
		void SetLinearOccurrences2(FeatureRef p_feature, int p_occurrences2);
		float LinearLength2(FeatureRef p_feature);
		void SetLinearLength2(FeatureRef p_feature, float p_length2);
		bool LinearReverse2(FeatureRef p_feature);
		void SetLinearReverse2(FeatureRef p_feature, bool p_reverse2);
		/// One of the two directions itself, for the case where an edge of the body was picked
		/// instead of one of the sketch's axes. p_direction is 1 or 2.
		void SetLinearDirection(
			FeatureRef p_feature, int p_direction, const gp_Dir& p_direction_value);
		gp_Vec LinearDirection(FeatureRef p_feature, int p_direction);

		// ------------------------------------------------------------------ pad
		//
		// The pad: extrudes a profile along its direction. Seven parameters read and written
		// through the functions below; the direction is the geometry helper above and the
		// "up to face" reference is kept on ExtrudeFeature itself.

		float ExtrudeLengthForward(FeatureRef p_feature);
		void SetExtrudeLengthForward(FeatureRef p_feature, float p_length);
		double ExtrudeAngleForward(FeatureRef p_feature);
		void SetExtrudeAngleForward(FeatureRef p_feature, double p_angle);
		double ExtrudeLengthRev(FeatureRef p_feature);
		void SetExtrudeLengthRev(FeatureRef p_feature, double p_length);
		double ExtrudeAngleRev(FeatureRef p_feature);
		void SetExtrudeAngleRev(FeatureRef p_feature, double p_angle);
		/// 0 forward, 1 reversed, 2 both ways, 3 symmetric.
		int ExtrudeDirType(FeatureRef p_feature);
		void SetExtrudeDirType(FeatureRef p_feature, int p_dir_type);
		/// 0 length, 1 through all, 2 up to face.
		int ExtrudeTypeOf(FeatureRef p_feature);
		void SetExtrudeTypeOf(FeatureRef p_feature, int p_extrude_type);
		/// 0 adds material (pad), 1 takes it away (pocket).
		int ExtrudeAddSubType(FeatureRef p_feature);
		void SetExtrudeAddSubType(FeatureRef p_feature, int p_add_sub_type);
		FeatureRef ExtrudeUpToFaceFeature(FeatureRef p_feature);
		std::string ExtrudeUpToFaceReference(FeatureRef p_feature);
		std::vector<std::string> ExtrudeUpToFaceNames(FeatureRef p_feature);
		void SetExtrudeUpToFaceTarget(
			FeatureRef p_feature,
			FeatureRef p_target,
			const std::string& p_reference,
			const std::vector<std::string>& p_names);
		/** Records a picked face and resolves it once, so the preview can be built right away
		 * and the mapped names of the face are known - which is what makes the reference
		 * survive a recompute and a save. */
		void ApplyExtrudeUpToFace(
			FeatureRef p_feature,
			const Part::TopoShape& p_picked,
			FeatureRef p_target,
			const std::string& p_reference);

		// ---------------------------------------------------------------- helix
		//
		// The helix: sweeps a profile along a spiral. Twelve parameters, the modes from
		// feature/HelixMode.h, and the line its axis may come from on HelixFeature itself.

		int HelixAddSubType(FeatureRef p_feature);
		void SetHelixAddSubType(FeatureRef p_feature, int p_add_sub_type);
		HelixMode HelixModeOf(FeatureRef p_feature);
		void SetHelixMode(FeatureRef p_feature, HelixMode p_mode);
		HelixAxisMode HelixAxisModeOf(FeatureRef p_feature);
		void SetHelixAxisMode(FeatureRef p_feature, HelixAxisMode p_axis_mode);
		double HelixPitch(FeatureRef p_feature);
		void SetHelixPitch(FeatureRef p_feature, double p_pitch);
		double HelixHeight(FeatureRef p_feature);
		void SetHelixHeight(FeatureRef p_feature, double p_height);
		double HelixTurns(FeatureRef p_feature);
		void SetHelixTurns(FeatureRef p_feature, double p_turns);
		double HelixAngle(FeatureRef p_feature);
		void SetHelixAngle(FeatureRef p_feature, double p_angle);
		double HelixGrowth(FeatureRef p_feature);
		void SetHelixGrowth(FeatureRef p_feature, double p_growth);
		bool HelixLeftHanded(FeatureRef p_feature);
		void SetHelixLeftHanded(FeatureRef p_feature, bool p_left_handed);
		bool HelixReversed(FeatureRef p_feature);
		void SetHelixReversed(FeatureRef p_feature, bool p_reversed);
		/// Where the axis ended up when the feature was last built: what the panel shows and
		/// what a document writes, so a helix comes back on the same axis.
		Maths::FVector3 HelixAxisBase(FeatureRef p_feature);
		void SetHelixAxisBase(FeatureRef p_feature, const Maths::FVector3& p_axis_base);
		Maths::FVector3 HelixAxisDirection(FeatureRef p_feature);
		void SetHelixAxisDirection(FeatureRef p_feature, const Maths::FVector3& p_axis_direction);
		/// The line the axis comes from (nullptr when there is none).
		FeatureRef HelixAxisFeature(FeatureRef p_feature);
		void SetHelixAxisFeature(FeatureRef p_feature, FeatureRef p_axis);

		// ---------------------------------------------------------------- pipe
		//
		// The pipe (additive or subtractive): sweeps a profile along a path. Four parameters,
		// the modes from feature/PipeMode.h, and the path on PipeFeature itself.

		int PipeAddSubType(FeatureRef p_feature);
		void SetPipeAddSubType(FeatureRef p_feature, int p_add_sub_type);
		PipeMode PipeModeOf(FeatureRef p_feature);
		void SetPipeMode(FeatureRef p_feature, PipeMode p_mode);
		PipeTransition PipeTransitionOf(FeatureRef p_feature);
		void SetPipeTransition(FeatureRef p_feature, PipeTransition p_transition);
		Maths::FVector3 PipeBinormal(FeatureRef p_feature);
		void SetPipeBinormal(FeatureRef p_feature, const Maths::FVector3& p_binormal);
		/// The feature the path lives in (nullptr when there is none).
		FeatureRef PipeSpine(FeatureRef p_feature);
		void SetPipeSpine(FeatureRef p_feature, FeatureRef p_spine);

		// Where a mirror's plane comes from - the four numbers a document stores
		// (MirrorFeature::PlaneType).
		constexpr int MirrorPlaneSketchNormal = 0;  ///< the plane of the sketch itself
		constexpr int MirrorPlaneSketchX = 1;       ///< the plane that holds its X axis
		constexpr int MirrorPlaneSketchY = 2;       ///< the plane that holds its Y axis
		constexpr int MirrorPlanePickedFace = 3;    ///< a planar face picked below

		/// The mirror: reflects the material of its originals (or the shape below) and keeps
		/// both. The plane lives on MirrorFeature, at double precision.
		int MirrorMode(FeatureRef p_feature);
		void SetMirrorMode(FeatureRef p_feature, int p_mode);
		int MirrorPlaneType(FeatureRef p_feature);
		void SetMirrorPlaneType(FeatureRef p_feature, int p_plane_type);
		/** Takes the plane from a planar face.
		 * @return false when the face is missing or is not planar. */
		bool MirrorApplyPlaneFromFace(FeatureRef p_feature, const Part::TopoShape& p_face);

		// -------------------------------------------------------------- profile
		//
		// The profile-based features share the profile link and the base-solid walk; the
		// restored base class owns them (FeatureBaseProfile).

		/** The face a profile-based feature is built from: the sketch named by the profile
		 * link, with its pose applied.
		 *
		 * A task panel needs it before the feature is built (to place its handle on the
		 * centre of the profile). */
		Part::TopoShape ProfileFace(FeatureRef p_feature);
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
		Part::TopoShape BaseSolidShape(FeatureRef p_feature);
		/** The world shape of the feature this one is built on (empty when there is none). */
		Part::TopoShape BaseWorldShape(FeatureRef p_feature);
		/** The base sub-shapes of a feature, read through the geometry backend query; the
		 * face/edge pair follows the feature's sub-value references. */
		Part::TopoShape BaseTopoFaceShape(FeatureRef p_feature);
		std::vector<Part::TopoShape> BaseTopoFaceShapes(FeatureRef p_feature);
		Part::TopoShape BaseTopoEdgeShape(FeatureRef p_feature);
		std::vector<Part::TopoShape> BaseTopoEdgeShapes(FeatureRef p_feature);

		/// The feature a scene entity is, in any body - nullptr when it is not one.
		FeatureRef FeatureOfEntity(::Ecs::Entity p_entity);

		// ---- the pose of a feature, read from its entity -------------------------------
		// The transform rows live in the scene's Ecs::TransformManager, keyed by entity; the
		// modelling-side cache on the Feature is kept in step by core/FeatureEntity.h.
		/// The feature's local matrix; identity when it has no scene or no transform row.
		Maths::FMatrix4 FeatureLocalMatrix(FeatureRef p_feature);

		// ---- and the shape and the name ------------------------------------------------
		/** The feature's shape, as a copy read on the geometry backend. The model shape
		 * belongs to the backend-owned Feature; callers that mutate it use SetFeatureShape. */
		Part::TopoShape FeatureShape(FeatureRef p_feature);
		/** The material the feature adds or removes (Feature::getToolShape), read on the
		 * geometry backend; empty for a feature that has no material of its own. */
		Part::TopoShape ToolShape(FeatureRef p_feature);
		/** The raw preview shape the last execute() produced, read on the geometry backend. */
		Part::TopoShape PreviewShape(FeatureRef p_feature);
		/// Replaces the feature's model shape (the primitives write their built shape this way).
		void SetFeatureShape(FeatureRef p_feature, const Part::TopoShape& p_shape);
		/** Delivers the final TopoShape of a sketch (display shape and profile face) from the
		 * sketch business side to the sketch feature. This is the only shape boundary between
		 * the sketch editor and the feature system. */
		void SetSketchResult(
			FeatureRef p_feature,
			const Part::TopoShape& p_shape,
			const Part::TopoShape& p_profile_shape);
		/// The feature's editor-facing name and tag (mirrored to its entity's info row).
		std::string FeatureName(FeatureRef p_feature);
		std::string FeatureTag(FeatureRef p_feature);
		/** Writes the feature's editor-facing name and tag to both the feature and its
		 * entity's Ecs::EntityInfoManager row (what the tree shows and a document saves). */
		void SetFeatureName(FeatureRef p_feature, const std::string& p_name);
		void SetFeatureTag(FeatureRef p_feature, const std::string& p_tag);
		/** The path a shape feature was imported from (empty for a shape made here). */
		std::string FeatureSourcePath(FeatureRef p_feature);
		void SetFeatureSourcePath(FeatureRef p_feature, const std::string& p_path);
		/** The external presentation handle of the feature's entity (the CTopoShape that
		 * draws and picks it), or nullptr when it has none. */
		Core::ECS::Components::CTopoShape* FeatureShapeHandle(FeatureRef p_feature);
		/** Asks the external presentation layer to rebuild the meshes of the feature's shape
		 * asynchronously (a JobSystem tessellation is scheduled). Used for shapes that changed
		 * without going through makeDone() (a cancelled panel restoring its parameters). Does
		 * nothing when the entity has no presentation handle. */
		void RefreshShapeDisplay(FeatureRef p_feature);
		/// The feature's world-space origin, and its world axes (0 forward, 1 up, 2 right).
		Maths::FVector3 FeatureWorldPosition(FeatureRef p_feature);
		Maths::FVector3 FeatureWorldAxis(FeatureRef p_feature, int p_axis);
		/** The feature's pose inside its body: the entity's transform row, read in one go.
		 *
		 * This is what a document writes as <Pose> and what the property panel edits. A feature
		 * that has no transform row answers with the identity pose - no actor is involved. */
		void FeatureLocalPose(
			FeatureRef p_feature,
			Maths::FVector3& p_position,
			Maths::FQuaternion& p_rotation,
			Maths::FVector3& p_scale);
		/// Writes that pose back into the entity's transform row (no-op without a row).
		void SetFeatureLocalPose(
			FeatureRef p_feature,
			const Maths::FVector3& p_position,
			const Maths::FQuaternion& p_rotation,
			const Maths::FVector3& p_scale);

		// --------------------------------------------------------------- sketch
		/** p_feature when it is a sketch, nullptr otherwise. The panels that used to write
		 * `dynamic_cast<SketcherFeature*>(ViewTool::getSelectedFeature())` use this. */
		FeatureRef AsSketch(FeatureRef p_feature);
		/// Sets the profile link of a profile-based feature.
		void SetProfile(FeatureRef p_feature, FeatureRef p_profile);

		// -------------------------------------------------------------- revolve
		//
		// The revolve: sweeps the profile around an axis (a groove sweeps it away).

		float RevolveAngle(FeatureRef p_feature);
		void SetRevolveAngle(FeatureRef p_feature, float p_angle);
		int RevolveAddSubType(FeatureRef p_feature);
		void SetRevolveAddSubType(FeatureRef p_feature, int p_add_sub_type);
		int RevolveAxisType(FeatureRef p_feature);
		void SetRevolveAxisType(FeatureRef p_feature, int p_axis_type);
		bool RevolveReverse(FeatureRef p_feature);
		void SetRevolveReverse(FeatureRef p_feature, bool p_reverse);
		Maths::FVector3 RevolveOrigin(FeatureRef p_feature);
		void SetRevolveOrigin(FeatureRef p_feature, const Maths::FVector3& p_origin);
	}
}
