#pragma once

// The operations of the feature system, dispatched on the type name a document stores.
//
// docs/FeatureRebuild.md (stage S5, "FeatureOps") is where the Feature subclasses go: an
// operation stops being a virtual method and becomes a function looked up by type. This is
// the table it is looked up in, and it is deliberately the only place that knows the list of
// types in both directions:
//
//   type string  <->  the feature it creates      (Create / AllTypes / IsKnown)
//   type string  -->  its operation               (Execute, below)
//
// FeatureTypeOf() answers the other direction - the type of a feature that exists - because a
// feature that is already built has to be written without being re-created first.
//
// Until the subclasses are gone, Execute and its neighbours forward to the virtual methods;
// the point of going through here now is that the dispatch has one home to move into, and that
// the call sites can stop caring which class they are talking to.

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
	class SketcherObj;
	class Feature;
	class FeatureData;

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

		/** Whether a feature is of this type - the type in its row.
		 *
		 * This is what a call site that used to dynamic_cast to a class uses now that the
		 * class is gone: a document writer, a task panel, the tree. */
		bool IsType(Feature const& p_feature, const char* p_type);

		/** Whether the feature's material is taken away from the shape below rather than
		 * added to it - a pocket, a groove, a loft cut, a fillet that cut in.
		 *
		 * A feature whose class is gone cannot answer this with a virtual method: the answer
		 * is part of what the type means, so it is dispatched here (and, until every type is
		 * data, the fallback asks the class). Every consumer that holds a `Feature*` - a
		 * pattern asking whether its originals take material away, a transform building its
		 * copies - goes through this rather than through the virtual. */
		bool IsToolSubtractive(Feature const& p_feature);

		/// Runs the feature's operation.
		///
		/// It forwards to the feature's own execute() until the subclasses are gone, and it
		/// is what a recompute, a document that is read back and a task panel's commit go
		/// through, so that the switch is a change in this file alone.
		bool Execute(Feature& p_feature);

		// ---------------------------------------------------------------- per type
		//
		// One pair per type whose class has been dissolved: the defaults the class's
		// constructor used to write, and the operation its execute() used to be. The pair
		// lives in its own file (FeatureOpsThickness.cpp, ...), so porting a type is that
		// one file plus one line in the table in FeatureOps.cpp.

		/// The thickness feature: hollows the shape below, opening the faces it was given.
		void CreateThickness(Feature& p_feature);
		bool ExecuteThickness(Feature& p_feature);

		/// The datum line: the display segment a helix or a mirror can use as an axis.
		void CreateDatumLine(Feature& p_feature);
		bool ExecuteDatumLine(Feature& p_feature);

		/// The datum plane: a parametric reference plane, attached by its mode. The nine
		/// parameters are read and written through the functions below; the modes themselves
		/// are feature/DatumPlaneMode.h.
		void CreateDatumPlane(Feature& p_feature);
		bool ExecuteDatumPlane(Feature& p_feature);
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

		/// The loft: skins the sections, caps the ends and fuses or cuts the result. The
		/// sub-type is an argument of its creation (an additive loft or a loft cut).
		void CreateLoft(Feature& p_feature, int p_addSubType);
		bool ExecuteLoft(Feature& p_feature);
		bool LoftIsSubtractive(Feature const& p_feature);

		/// The fillet: rounds the picked edges of the shape below. Its eight parameters are
		/// read and written through the functions below, which the panels use as well.
		void CreateFillet(Feature& p_feature);
		bool ExecuteFillet(Feature& p_feature);
		bool FilletIsSubtractive(Feature const& p_feature);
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

		/// The chamfer: bevels the picked edges. Same arrangement as the fillet - twelve
		/// parameters, read and written through the functions below.
		void CreateChamfer(Feature& p_feature);
		bool ExecuteChamfer(Feature& p_feature);
		bool ChamferIsSubtractive(Feature const& p_feature);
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

		// ------------------------------------------------------------ geometry
		//
		// What a type carries that is not a parameter: a direction, an axis or a plane, at
		// double precision (feature/FeatureGeomData.h). Read through the row with the member
		// as the fallback, like the links: while a class still owns one, the row follows it.

		/// The direction a pad is extruded in (ExtrudeFeature::finalDir).
		gp_Vec ExtrudeDirection(Feature const& p_feature);
		void SetExtrudeDirection(Feature& p_feature, const gp_Vec& p_direction);
		/// The axis a revolve sweeps around.
		gp_Ax1 RevolveAxis(Feature const& p_feature);
		void SetRevolveAxis(Feature& p_feature, const gp_Ax1& p_axis);
		/// The axis a circular pattern turns about.
		gp_Ax1 PolarAxis(Feature const& p_feature);
		void SetPolarAxis(Feature& p_feature, const gp_Ax1& p_axis);
		/** The plane a mirror reflects across. */
		gp_Ax2 MirrorPlane(Feature const& p_feature);
		void SetMirrorPlane(Feature& p_feature, const gp_Ax2& p_plane);

		// Where a circular pattern's axis comes from - the four numbers a document stores
		// (PolarPatternFeature::AxisType before the class goes away).
		constexpr int PolarAxisSketchX = 0;      ///< the X axis of the sketch
		constexpr int PolarAxisSketchY = 1;      ///< its Y axis
		constexpr int PolarAxisSketchNormal = 2; ///< its normal (the default)
		constexpr int PolarAxisPickedEdge = 3;   ///< an edge picked on the shape below

		/// The circular pattern: repeats the material of its originals around an axis.
		void CreatePolarPattern(Feature& p_feature);
		bool ExecutePolarPattern(Feature& p_feature);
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
		// (LinearPatternFeature::DirectionType before the class goes away).
		constexpr int LinearDirectionSketchX = 0;      ///< the X axis of the sketch
		constexpr int LinearDirectionSketchY = 1;      ///< its Y axis
		constexpr int LinearDirectionSketchNormal = 2; ///< its normal (the default)
		constexpr int LinearDirectionPickedEdge = 3;   ///< an edge picked on the shape below

		/// How a pattern's length is read: the step between instances, or the whole extent.
		constexpr int LinearDimensionExtent = 0;
		constexpr int LinearDimensionSpacing = 1;

		/// The linear pattern: repeats its originals along one or two directions.
		void CreateLinearPattern(Feature& p_feature);
		bool ExecuteLinearPattern(Feature& p_feature);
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
		// The same six for the second direction (the "2" keys the document writes).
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

		/// The pad: extrudes a profile along its direction. Seven row parameters, read and
		/// written through the functions below; the direction is the geometry row and the
		/// "up to face" reference is the link row (UpToFaceData).
		void CreateExtrude(Feature& p_feature, int p_addSubType);
		bool ExecuteExtrude(Feature& p_feature);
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
		/** True for a pocket: what a pattern picks its cut/fuse from (see
		 * TransformHelper::BuildFeatureModeResult). */
		bool ExtrudeIsSubtractive(Feature const& p_feature);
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

		/// The helix: sweeps a profile along a spiral. Twelve row parameters, the modes from
		/// feature/HelixMode.h, and the line its axis may come from in the link row.
		void CreateHelix(Feature& p_feature, int p_addSubType);
		bool ExecuteHelix(Feature& p_feature);
		int HelixAddSubType(Feature const& p_feature);
		void SetHelixAddSubType(Feature& p_feature, int p_add_sub_type);
		/// True for a helix that cuts (AdditiveHelix vs SubtractiveHelix).
		bool HelixIsSubtractive(Feature const& p_feature);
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
		/// The line the axis comes from, read from the link row (nullptr when there is none).
		Feature* HelixAxisFeature(Feature& p_feature);
		void SetHelixAxisFeature(Feature& p_feature, Feature* p_axis);

		/// The pipe (additive or subtractive): sweeps a profile along a path. Its four
		/// parameters are row values, read and written through the functions below; the modes
		/// are feature/PipeMode.h and the path is the link row.
		void CreatePipe(Feature& p_feature, int p_addSubType);
		bool ExecutePipe(Feature& p_feature);
		int PipeAddSubType(Feature const& p_feature);
		void SetPipeAddSubType(Feature& p_feature, int p_add_sub_type);
		/// True for a subtractive pipe (a groove).
		bool PipeIsSubtractive(Feature const& p_feature);
		PipeMode PipeModeOf(Feature const& p_feature);
		void SetPipeMode(Feature& p_feature, PipeMode p_mode);
		PipeTransition PipeTransitionOf(Feature const& p_feature);
		void SetPipeTransition(Feature& p_feature, PipeTransition p_transition);
		Maths::FVector3 PipeBinormal(Feature const& p_feature);
		void SetPipeBinormal(Feature& p_feature, const Maths::FVector3& p_binormal);
		/** The feature the path lives in, read from the link row (nullptr when it is empty or
		 * the feature it names is gone). */
		Feature* PipeSpine(Feature& p_feature);
		void SetPipeSpine(Feature& p_feature, Feature* p_spine);

		// Where a mirror's plane comes from - the four numbers a document stores
		// (MirrorFeature::PlaneType before the class goes away).
		constexpr int MirrorPlaneSketchNormal = 0;  ///< the plane of the sketch itself
		constexpr int MirrorPlaneSketchX = 1;       ///< the plane that holds its X axis
		constexpr int MirrorPlaneSketchY = 2;       ///< the plane that holds its Y axis
		constexpr int MirrorPlanePickedFace = 3;    ///< a planar face picked below

		/// The mirror: reflects the material of its originals (or the shape below) and keeps
		/// both. The plane lives in the geometry row, at double precision.
		void CreateMirror(Feature& p_feature);
		bool ExecuteMirror(Feature& p_feature);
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

		/// The revolve: sweeps the profile around an axis (a groove sweeps it away).
		/** The face a profile-based feature is built from: the sketch named by the profile
		 * link, with its pose applied.
		 *
		 * A task panel needs it before the feature is built (to place its handle on the
		 * centre of the profile), and a type whose class is gone cannot offer the method the
		 * class used to have. */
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
		/** The feature a scene entity is, in any body - nullptr when it is not one.
		 *
		 * The lookup the editor needs when all it has is an entity (a picked actor's, a tree
		 * row's): it does not go through the actor, so it keeps working while a feature is out
		 * of the scene in a task panel's rollback, and after S4 takes Feature off the Actor
		 * hierarchy (docs/FeatureRebuild.md §4b). */
		Feature* FeatureOfEntity(::Ecs::Entity p_entity);

		// ---- the pose of a feature, read from its entity -------------------------------
		// The transform rows live in the scene's Ecs::TransformManager, keyed by entity, so a
		// feature's pose does not need an editor object at all (stage C of
		// docs/FeatureRebuild.md: there is none any more).
		/// The feature's local matrix; identity when it has no scene or no transform row.
		Maths::FMatrix4 FeatureLocalMatrix(Feature const& p_feature);
		// ---- and the shape and the name, the same way ---------------------------------
		// The shape already lives in a row keyed by entity (core/component/TopoShapeManager.h;
		// CTopoShape is its handle), and the name and tag in Ecs::EntityInfoManager. Reading them
		// by entity is what lets stage S4 take Feature off the Actor hierarchy.
		/** The feature's shape, read by its entity.
		 *
		 * This is the call site's replacement for the actor-side accessor (TopoActor::
		 * GetTopoShape): while the feature is in a scene it hands back the very row that
		 * accessor resolved to, so swapping the two is behaviour-preserving. A feature that is
		 * out of the scene - a task panel has rolled it back, or it is on its way to being
		 * deleted - has no row, and the answer then is the staging copy its CTopoShape keeps
		 * (core/component/CTopoShape.h), which is what the actor-side accessor returned as well.
		 * When neither exists the row is made, empty, on demand. */
		Part::TopoShape& FeatureShape(Feature& p_feature);
		/// The feature's editor-facing name and tag, read by its entity.
		std::string FeatureName(Feature const& p_feature);
		std::string FeatureTag(Feature const& p_feature);
		/** Writes the feature's editor-facing name and tag.
		 *
		 * The write side of the two above, and a call site's replacement for Actor::SetName /
		 * SetTag: it writes the same row - the scene's Ecs::EntityInfoManager, keyed by the
		 * entity, which is what the tree shows and what a document saves. A feature that is out
		 * of the scene has no row there, and the actor keeps the copy, exactly as before.
		 *
		 * There is no name in the feature's own row (FeatureData) on purpose: a copy there would
		 * be a second truth a rename leaves stale, which is what docs/FeatureRebuild.md §4b.4
		 * settled for the visibility flag as well. */
		void SetFeatureName(Feature& p_feature, const std::string& p_name);
		void SetFeatureTag(Feature& p_feature, const std::string& p_tag);
		/** The render handle of the feature's entity: the CTopoShape that draws and picks it.
		 *
		 * That component belongs to the entity, not to a class: today it sits on the feature
		 * itself, and after stage S4 it sits on the anchor actor the entity is drawn through
		 * (docs/FeatureRebuild.md §4b). So this is the by-entity form of the
		 * `GetComponent<CTopoShape>()` calls, and the call sites that write a shape into the
		 * feature - a task panel does that on every preview - ask for the handle here instead of
		 * reaching for the actor. nullptr when the entity is not in a scene.
		 *
		 * Do not call this to read the shape: that is FeatureShape, which answers with the row or
		 * its staging copy even for a feature that is out of the scene. */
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
		/** The actor the entity is drawn through: the render object of this feature.
		 *
		 * The render side is the only thing left that is an actor (docs/FeatureRebuild.md §4b):
		 * the tree's eye, the hidden children a document records and the topology actors all hang
		 * under it. nullptr when the entity is not in a scene. */

		/** The sketch object of a sketch feature, out of its own row (SketchData).
		 *
		 * nullptr for a feature that is not a sketch. This is the accessor the code that used to
		 * hold a SketcherFeature* moves to: the object is the geometry, and the row is where it
		 * lives.
		 * @param p_feature any feature; only a sketch answers with an object. */
		SketcherObj* SketcherObjectOf(Feature& p_feature);
		/** p_feature when it is a sketch, nullptr otherwise. The panels that used to write
		 * `dynamic_cast<SketcherFeature*>(ViewTool::getSelectedFeature())` use this. */
		Feature* AsSketch(Feature* p_feature);
		/// The sketch: creates its row and the sketch object in it, and builds its shape.
		void CreateSketch(Feature& p_feature);
		bool ExecuteSketch(Feature& p_feature);
		/** The feature's sketch object, whatever kind of feature it is: a sketch is itself, and
		 * a feature built from one reports the sketch it was built from (the profile link). */
		SketcherObj* SketchObjectUnder(Feature& p_feature);
		/// The profile link itself (FeatureData::profile), for the code that used to call
		/// setProfile() on a class that is gone.
		void SetProfile(Feature& p_feature, Feature* p_profile);		void CreateRevolve(Feature& p_feature, int p_addSubType);
		bool ExecuteRevolve(Feature& p_feature);
		bool RevolveIsSubtractive(Feature const& p_feature);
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
