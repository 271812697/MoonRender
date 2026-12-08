// The helix, as an operation instead of a class.
//
// Same treatment as the pipe (see FeatureOpsPipe.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature whose row says "Helix" or
// "HelixCut", and this file is what those types do. Its twelve parameters are row values read
// and written through the functions below; the modes themselves live in feature/HelixMode.h and
// the line the axis may come from is the link row (AxisLinkData).

#include "TopoShape.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureKeys.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"
#include "feature/HelixMode.h"
#include "feature/SubShapeRef.h"
#include "Sketcher/SketcherObj.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepBndLib.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <Bnd_Box.hxx>
#include <GeomAbs_CurveType.hxx>
#include <GeomFill_Trihedron.hxx>
#include <Precision.hxx>
#include <ShapeFix_Solid.hxx>
#include <ShapeFix_ShapeTolerance.hxx>
#include <Standard_Failure.hxx>
#include <TopAbs.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax3.hxx>
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			constexpr double kPi = 3.14159265358979323846;
			/** FreeCAD's default, and the factor the result's tolerance is opened by: a
			 * helical sweep is an approximation, and the fusion below needs that much room to
			 * succeed. */
			constexpr double kTolerance = 0.1;

			double toRadians(double p_degrees)
			{
				return p_degrees * kPi / 180.0;
			}

			double toDegrees(double p_radians)
			{
				return p_radians * 180.0 / kPi;
			}

			bool isNull(const Maths::FVector3& p_vector)
			{
				return Maths::FVector3::Length(p_vector) < 1.0e-12f;
			}

			/** A straight edge of the shape, as the point it starts at and its direction: what
			 * a datum line - or any feature that carries a line, an edge of the body that was
			 * picked - hands over as an axis. */
			bool lineOfShape(
				const TopoDS_Shape& p_shape, gp_Pnt& p_base, gp_Dir& p_direction)
			{
				if (p_shape.IsNull()) {
					return false;
				}
				for (TopExp_Explorer explorer(p_shape, TopAbs_EDGE);
					explorer.More();
					explorer.Next()) {
					const BRepAdaptor_Curve curve(TopoDS::Edge(explorer.Current()));
					if (curve.GetType() != GeomAbs_Line) {
						continue;
					}
					p_base = curve.Value(curve.FirstParameter());
					p_direction = curve.Line().Direction();
					return true;
				}
				return false;
			}

			/** The center of the shape's bounding box: where the profile is taken to be, the
			 * same reading FreeCAD's helix takes of its profile. */
			bool centerOfShape(const TopoDS_Shape& p_shape, gp_Pnt& p_center)
			{
				if (p_shape.IsNull()) {
					return false;
				}
				Bnd_Box box;
				BRepBndLib::Add(p_shape, box);
				if (box.IsVoid()) {
					return false;
				}
				double xMin, yMin, zMin, xMax, yMax, zMax;
				box.Get(xMin, yMin, zMin, xMax, yMax, zMax);
				p_center = gp_Pnt(
					(xMin + xMax) * 0.5, (yMin + yMax) * 0.5, (zMin + zMax) * 0.5);
				return true;
			}

			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;

			/** Works the derived parameters out and says whether they can be built with: the
			 * validation, and the arithmetic, of FreeCAD's helix. Reads the three the mode takes
			 * from the row and writes back the ones it computes. */
			bool normalizeParameters(Feature& p_feature)
			{
				// The five values the modes work with, read off the row once: every mode takes
				// three of them and computes the others, and the computed ones go back into the
				// row below.
				double pitch = HelixPitch(p_feature);
				double height = HelixHeight(p_feature);
				double turns = HelixTurns(p_feature);
				double angle = HelixAngle(p_feature);
				double growth = HelixGrowth(p_feature);
				// Which three of the five parameters are given, and which are worked out from
				// them: the arithmetic, and the complaints, of FreeCAD's helix.
				switch (HelixModeOf(p_feature)) {
				case HelixMode::PitchHeightAngle:
					if (pitch < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the pitch is too small", p_feature.GetName());
						return false;
					}
					if (height < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the height is too small", p_feature.GetName());
						return false;
					}
					turns = height / pitch;
					growth = pitch * std::tan(toRadians(angle));
					break;
				case HelixMode::PitchTurnsAngle:
					if (pitch < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the pitch is too small", p_feature.GetName());
						return false;
					}
					if (turns < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the number of turns is too small",
							p_feature.GetName());
						return false;
					}
					height = turns * pitch;
					growth = pitch * std::tan(toRadians(angle));
					break;
				case HelixMode::HeightTurnsAngle:
					if (height < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the height is too small", p_feature.GetName());
						return false;
					}
					if (turns < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the number of turns is too small",
							p_feature.GetName());
						return false;
					}
					pitch = height / turns;
					growth = pitch * std::tan(toRadians(angle));
					break;
				case HelixMode::HeightTurnsGrowth:
					if (turns < Precision::Confusion()) {
						CORE_ERROR(
							"{0}: the number of turns is too small",
							p_feature.GetName());
						return false;
					}
					if (height < Precision::Confusion()
						&& std::abs(growth) < Precision::Confusion()
						&& turns > 1.0) {
						CORE_ERROR(
							"{0}: either the height or the growth has to be given",
							p_feature.GetName());
						return false;
					}
					pitch = height / turns;
					if (height > 0.0) {
						angle = toDegrees(std::atan(turns * growth / height));
					}
					// A flat spiral (no height) is a perfectly good helix, and FreeCAD leaves
					// the angle alone there so that going back to another mode still works.
					break;
				}
				// Every mode leaves all five consistent, and the document carries the computed
				// ones as well, so they are written back before anything reads them again.
				SetHelixPitch(p_feature, pitch);
				SetHelixHeight(p_feature, height);
				SetHelixTurns(p_feature, turns);
				SetHelixAngle(p_feature, angle);
				SetHelixGrowth(p_feature, growth);
				return true;
			}

			/** Decides where the axis is: the datum line when one was given, one of the
			 * profile's own axes otherwise. */
			bool resolveAxis(Feature& p_feature, const Part::TopoShape& p_profileFace)
			{
				// Read off the row once: this decides the axis from it in four places.
				const HelixAxisMode axisMode = HelixAxisModeOf(p_feature);
				Feature* axisLine = HelixAxisFeature(p_feature);
				if (axisLine != nullptr) {
					if (axisMode != HelixAxisMode::Reference) {
						// The axis is one of the sketch's own: a line that happens to be
						// selected in the tree or the viewport is not what this helix winds
						// around.
						CORE_INFO(
							"{0}: the axis is set to a sketch axis ('{1}'), so the picked "
							"line ('{2}') is left alone",
							p_feature.GetName(),
							HelixAxisModeLabel(axisMode),
							axisLine->GetName());
					}
					else {
						gp_Pnt base;
						gp_Dir direction;
						Part::TopoShape axisShape;
						const std::vector<std::string>& references
							= p_feature.getSubValues();
						if (!references.empty() && !references[0].empty()) {
							// The axis was picked as an edge of that feature: the reference is
							// resolved against it, the way a pipe's path reference is.
							std::vector<std::vector<std::string>>& names
								= p_feature.referenceNames();
							if (names.size() < references.size()) {
								names.resize(references.size());
							}
							axisShape = ResolveSubShapeRef(
								*axisLine,
								references[0],
								names[0],
								p_feature.GetName());
						}
						else {
							axisShape = axisLine->getWorldTopoShape();
						}
						// The axis is a line that feature carries - a datum line, or anything
						// else that hands over a straight edge. Its shape is read with its pose
						// applied, the way the shape of a feature is read everywhere else.
						if (lineOfShape(axisShape.getShape(), base, direction)) {
							SetHelixAxisBase(p_feature, Maths::FVector3(
								static_cast<float>(base.X()),
								static_cast<float>(base.Y()),
								static_cast<float>(base.Z())));
							SetHelixAxisDirection(p_feature, Maths::FVector3(
								static_cast<float>(direction.X()),
								static_cast<float>(direction.Y()),
								static_cast<float>(direction.Z())));
							return true;
						}
						CORE_ERROR(
							"{0}: the axis it was given ('{1}') has no straight edge to wind "
							"around",
							p_feature.GetName(),
							axisLine->GetName());
						return false;
					}
				}

				// The axis is a picked line, and none was: worth saying, because the three
				// sketch axes below would build a coil just fine and quietly ignore what was
				// asked for.
				if (axisMode == HelixAxisMode::Reference) {
					CORE_ERROR(
						"{0}: its axis is a picked line, and none was picked",
						p_feature.GetName());
					return false;
				}
				// One of the sketch's own axes, all of them through the origin of the sketch:
				// the vertical and the horizontal one lie *in* the profile's plane, the normal
				// leaves it. A helix winds *around* its axis with the profile carried around
				// it, so the further the profile sits from the axis the wider the coil - which
				// is why an axis in the plane is the one to pick for a coil, and why the normal
				// (the profile centred on the axis) gives a coil with no radius at all.
				Feature* profile = GetProfile(p_feature);
				if (profile == nullptr) {
					CORE_ERROR(
						"{0}: it has no profile sketch to take an axis from",
						p_feature.GetName());
					return false;
				}
				// The sketch's pose comes from its transform row (FeatureOps::FeatureWorld*), not
				// from the actor: stage S4 of docs/FeatureRebuild.md.
				SetHelixAxisBase(p_feature, FeatureWorldPosition(*profile));
				Maths::FVector3 axisDirection;
				switch (axisMode) {
				case HelixAxisMode::Normal:
					axisDirection = FeatureWorldAxis(*profile, 0);
					break;
				case HelixAxisMode::Horizontal:
					axisDirection = FeatureWorldAxis(*profile, 2);
					break;
				case HelixAxisMode::Vertical:
				default:
					axisDirection = FeatureWorldAxis(*profile, 1);
					break;
				}
				SetHelixAxisDirection(p_feature, axisDirection);
				if (Maths::FVector3::Length(axisDirection) < 1.0e-6f) {
					CORE_ERROR(
						"{0}: its profile sketch has no plane to take an axis from",
						p_feature.GetName());
					return false;
				}
				SetHelixAxisDirection(
					p_feature, Maths::FVector3::Normalize(axisDirection));
				return true;
			}

			/** The wire the helix sweeps the profile along: OCC's spiral, moved onto the axis
			 * this feature was given. */
			Part::TopoShape helixPath(
				Feature& p_feature,
				const Part::TopoShape& p_profileFace,
				double p_breakAtTurn)
			{
				// Read off the row once: the path is built from the parameters execute() has
				// just normalized and resolved.
				const HelixMode mode = HelixModeOf(p_feature);
				const double angle = HelixAngle(p_feature);
				const double height = HelixHeight(p_feature);
				const double turns = HelixTurns(p_feature);
				const double growth = HelixGrowth(p_feature);
				const bool leftHanded = HelixLeftHanded(p_feature);
				const bool reversed = HelixReversed(p_feature);
				const Maths::FVector3 axisBase = HelixAxisBase(p_feature);
				const Maths::FVector3 axisDirection = HelixAxisDirection(p_feature);
				const bool growthMode = mode == HelixMode::HeightTurnsGrowth;
				// A tapered helix with no angle is a straight one, and the angle it carries is
				// then whatever the mode before it left there (see normalizeParameters).
				const double pathAngle
					= std::abs(angle) < Precision::Confusion() ? 0.0 : angle;

				const gp_Pnt axisPoint(axisBase.x, axisBase.y, axisBase.z);
				const gp_Dir axisDir(axisDirection.x, axisDirection.y, axisDirection.z);
				const Maths::FVector3 axisVector = axisDirection;

				// The direction from the axis towards where the helix has to start - the cross
				// product of the axis with the profile's normal, the same construction FreeCAD
				// uses to find the radius the profile sits at.
				gp_Pln plane;
				if (!p_profileFace.findPlane(plane)) {
					throw Base::ValueError("the profile is not planar");
				}
				const gp_Dir profileNormal = plane.Axis().Direction();
				const Maths::FVector3 normal(
					static_cast<float>(profileNormal.X()),
					static_cast<float>(profileNormal.Y()),
					static_cast<float>(profileNormal.Z()));
				Maths::FVector3 start = Maths::FVector3::Cross(axisVector, normal);
				if (isNull(start)) {
					// The axis is (nearly) along the profile's normal: only the twist of the
					// helix matters then, and any direction in the profile's plane will do.
					start = Maths::FVector3::Cross(
						normal, Maths::FVector3(1.0f, 2.0f, 3.0f));
					if (isNull(start)) {
						start = Maths::FVector3::Cross(
							normal, Maths::FVector3(3.0f, 2.0f, 1.0f));
					}
				}
				start = Maths::FVector3::Normalize(start);
				const gp_Dir startDir(start.x, start.y, start.z);

				gp_Pnt profileCenter;
				if (!centerOfShape(p_profileFace.getShape(), profileCenter)) {
					throw Base::ValueError("the profile has no shape to wind around");
				}
				const Maths::FVector3 center(
					static_cast<float>(profileCenter.X()),
					static_cast<float>(profileCenter.Y()),
					static_cast<float>(profileCenter.Z()));
				const Maths::FVector3 base(axisBase.x, axisBase.y, axisBase.z);

				// The radius the profile sits at, measured from the axis along "start" - with
				// the factor of 100 FreeCAD puts in front of it: the profile has to stay small
				// compared to the curvature of the helix. The offset is scaled back with the
				// square of that factor below.
				const float axisOffset
					= 100.0f * Maths::FVector3::Dot(center - base, start);
				double radius = std::abs(axisOffset);
				const bool turned = axisOffset < 0.0f;
				const double startOffset = 10000.0
					* std::abs(
						(pathAngle <= 0.0 ? 1.0 : 0.0)
							* Maths::FVector3::Dot(center, axisVector)
						- Maths::FVector3::Dot(base, axisVector));

				if (radius < Precision::Confusion()) {
					// The profile sits on the axis: that only works while the axis is out of
					// the profile's plane, and it leaves the helix with a radius to fall back
					// on.
					if (std::abs(Maths::FVector3::Dot(axisVector, normal))
						< Precision::Confusion()) {
						throw Base::ValueError(
							"the helix would wind through its own profile and intersect "
							"itself");
					}
					radius = 1000.0;
				}

				const double radiusTop = growthMode
					? radius + turns * growth
					: radius + height * std::tan(toRadians(pathAngle));

				// The helix is built with its axis on +Z and its start at (radius, 0, 0); what
				// follows moves it onto the axis this feature was given, with its start in the
				// plane of the profile.
				TopoDS_Shape path = Part::TopoShape().makeSpiralHelix(
					radius, radiusTop, height, turns, p_breakAtTurn, leftHanded);
				if (path.IsNull()) {
					throw Base::ValueError("OCC could not build the helix");
				}

				const gp_Pnt origin(0.0, 0.0, 0.0);
				const gp_Dir asBuiltAxis(0.0, 0.0, 1.0);
				const gp_Dir asBuiltStart(1.0, 0.0, 0.0);
				gp_Trsf move;
				if (std::abs(startOffset) > 0.0) {
					move.SetTranslation(startOffset * gp_Vec(asBuiltAxis));
					path.Move(TopLoc_Location(move));
				}
				if (reversed) {
					// Undo the radius factor the offset above was scaled by.
					move.SetRotation(gp_Ax1(origin, asBuiltStart), kPi);
					path.Move(TopLoc_Location(move));
				}
				if (turned) {
					move.SetRotation(gp_Ax1(origin, asBuiltAxis), kPi);
					path.Move(TopLoc_Location(move));
				}
				move.SetTransformation(
					gp_Ax3(origin, asBuiltAxis, asBuiltStart),
					gp_Ax3(axisPoint, axisDir, startDir));
				path.Move(TopLoc_Location(move).Inverted());

				Part::TopoShape wire;
				wire.setShape(path);
				return wire;
			}
		}

		void CreateHelix(Feature& p_feature, int p_addSubType)
		{
			// The parameters are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A key
			// that is already there is left alone (a document being read fills the row in right
			// after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				// This one is an argument, not a default: it is what tells an additive helix
				// from a subtractive one, so it is always written.
				data->SetInteger(FeatureKeys::kAddSubType, p_addSubType);
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has(FeatureKeys::kMode)) {
					data->SetInteger(
						FeatureKeys::kMode, static_cast<int>(HelixMode::PitchHeightAngle));
				}
				if (!has(FeatureKeys::kAxisMode)) {
					data->SetInteger(
						FeatureKeys::kAxisMode, static_cast<int>(HelixAxisMode::Vertical));
				}
				// The arithmetic defaults are FreeCAD's, so a helix made without touching them
				// comes out the same there.
				if (!has(FeatureKeys::kPitch)) {
					data->SetNumber(FeatureKeys::kPitch, 10.0);
				}
				if (!has(FeatureKeys::kHeight)) {
					data->SetNumber(FeatureKeys::kHeight, 10.0);
				}
				if (!has(FeatureKeys::kTurns)) {
					data->SetNumber(FeatureKeys::kTurns, 1.0);
				}
				if (!has(FeatureKeys::kAngle)) {
					data->SetNumber(FeatureKeys::kAngle, 0.0);
				}
				if (!has(FeatureKeys::kGrowth)) {
					data->SetNumber(FeatureKeys::kGrowth, 0.0);
				}
				if (!has(FeatureKeys::kLeftHanded)) {
					data->SetFlag(FeatureKeys::kLeftHanded, false);
				}
				if (!has(FeatureKeys::kReversed)) {
					data->SetFlag(FeatureKeys::kReversed, false);
				}
				// Where the axis ended up when the feature was last built: what the panel shows
				// and what a document writes down, so a helix comes back on the same axis even
				// when it was worked out from the profile.
				if (!has(FeatureKeys::kAxisBase)) {
					data->SetVector(FeatureKeys::kAxisBase, Maths::FVector3(0.0f, 0.0f, 0.0f));
				}
				if (!has(FeatureKeys::kAxisDir)) {
					data->SetVector(FeatureKeys::kAxisDir, Maths::FVector3(0.0f, 0.0f, 1.0f));
				}
			}
		}

		int HelixAddSubType(Feature const& p_feature)
		{
			return IntOf(p_feature, FeatureKeys::kAddSubType, 0);
		}

		void SetHelixAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			SetIntOf(p_feature, FeatureKeys::kAddSubType, p_add_sub_type);
		}

		bool HelixIsSubtractive(Feature const& p_feature)
		{
			// What HelixFeature::isToolSubtractive() answered (a SubtractiveHelix cuts).
			return HelixAddSubType(p_feature) == 1;
		}

		HelixMode HelixModeOf(Feature const& p_feature)
		{
			return static_cast<HelixMode>(IntOf(
				p_feature, FeatureKeys::kMode, static_cast<int>(HelixMode::PitchHeightAngle)));
		}

		void SetHelixMode(Feature& p_feature, HelixMode p_mode)
		{
			SetIntOf(p_feature, FeatureKeys::kMode, static_cast<int>(p_mode));
		}

		HelixAxisMode HelixAxisModeOf(Feature const& p_feature)
		{
			return static_cast<HelixAxisMode>(IntOf(
				p_feature, FeatureKeys::kAxisMode, static_cast<int>(HelixAxisMode::Vertical)));
		}

		void SetHelixAxisMode(Feature& p_feature, HelixAxisMode p_axis_mode)
		{
			SetIntOf(p_feature, FeatureKeys::kAxisMode, static_cast<int>(p_axis_mode));
		}

		double HelixPitch(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kPitch, 10.0);
		}

		void SetHelixPitch(Feature& p_feature, double p_pitch)
		{
			SetNumberOf(p_feature, FeatureKeys::kPitch, p_pitch);
		}

		double HelixHeight(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kHeight, 10.0);
		}

		void SetHelixHeight(Feature& p_feature, double p_height)
		{
			SetNumberOf(p_feature, FeatureKeys::kHeight, p_height);
		}

		double HelixTurns(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kTurns, 1.0);
		}

		void SetHelixTurns(Feature& p_feature, double p_turns)
		{
			SetNumberOf(p_feature, FeatureKeys::kTurns, p_turns);
		}

		double HelixAngle(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kAngle, 0.0);
		}

		void SetHelixAngle(Feature& p_feature, double p_angle)
		{
			SetNumberOf(p_feature, FeatureKeys::kAngle, p_angle);
		}

		double HelixGrowth(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kGrowth, 0.0);
		}

		void SetHelixGrowth(Feature& p_feature, double p_growth)
		{
			SetNumberOf(p_feature, FeatureKeys::kGrowth, p_growth);
		}

		bool HelixLeftHanded(Feature const& p_feature)
		{
			return FlagOf(p_feature, FeatureKeys::kLeftHanded, false);
		}

		void SetHelixLeftHanded(Feature& p_feature, bool p_left_handed)
		{
			SetFlagOf(p_feature, FeatureKeys::kLeftHanded, p_left_handed);
		}

		bool HelixReversed(Feature const& p_feature)
		{
			return FlagOf(p_feature, FeatureKeys::kReversed, false);
		}

		void SetHelixReversed(Feature& p_feature, bool p_reversed)
		{
			SetFlagOf(p_feature, FeatureKeys::kReversed, p_reversed);
		}

		Maths::FVector3 HelixAxisBase(Feature const& p_feature)
		{
			return VectorOf(p_feature, FeatureKeys::kAxisBase, Maths::FVector3(0.0f, 0.0f, 0.0f));
		}

		void SetHelixAxisBase(Feature& p_feature, const Maths::FVector3& p_axis_base)
		{
			SetVectorOf(p_feature, FeatureKeys::kAxisBase, p_axis_base);
		}

		Maths::FVector3 HelixAxisDirection(Feature const& p_feature)
		{
			return VectorOf(p_feature, FeatureKeys::kAxisDir, Maths::FVector3(0.0f, 0.0f, 1.0f));
		}

		void SetHelixAxisDirection(
			Feature& p_feature, const Maths::FVector3& p_axis_direction)
		{
			SetVectorOf(p_feature, FeatureKeys::kAxisDir, p_axis_direction);
		}

		Feature* HelixAxisFeature(Feature& p_feature)
		{
			// The axis is a link: an entity in the row (AxisLinkData).
			if (AxisLinkData* row
				= GetEcsContext.GetAxisLinkManager().Find(p_feature.GetEntity())) {
				if (!row->axis.isNull()) {
					return ResolveLinkIn(p_feature, row->axis);
				}
			}
			return nullptr;
		}

		void SetHelixAxisFeature(Feature& p_feature, Feature* p_axis)
		{
			EcsManager<AxisLinkData>& manager = GetEcsContext.GetAxisLinkManager();
			if (!manager.HasComponent(p_feature.GetEntity())) {
				manager.Create(p_feature.GetEntity());
			}
			if (AxisLinkData* row = manager.Find(p_feature.GetEntity())) {
				row->axis
					= p_axis != nullptr ? p_axis->GetEntity() : ::Ecs::Entity{};
				// The link row follows the value, the same way it does for the profile and a
				// pipe's path.
				MirrorLinks(p_feature);
			}
		}

		bool ExecuteHelix(Feature& p_feature)
		{
			const int addSubType = HelixAddSubType(p_feature);
			try {
				// The body this helix grows out of, or the cut it makes: the base itself, or
				// the first solid below it when the base is the profile sketch (see
				// BaseSolidShape).
				Part::TopoShape baseShape = BaseSolidShape(p_feature);

				if (!normalizeParameters(p_feature)) {
					return false;
				}

				const Part::TopoShape profileFace = ProfileFace(p_feature);
				if (profileFace.isNull()
					|| profileFace.getShape().ShapeType() != TopAbs_FACE) {
					CORE_ERROR(
						"{0}: it has no profile sketch with a closed profile to sweep",
						p_feature.GetName());
					return false;
				}
				// Only a planar profile is carried along a helix, the way FreeCAD's helix only
				// accepts one: the cap of the swept solid is built from the profile itself,
				// which needs it flat.
				{
					gp_Pln plane;
					if (!profileFace.findPlane(plane)) {
						CORE_ERROR(
							"{0}: its profile has to be planar to be swept along a helix",
							p_feature.GetName());
						return false;
					}
				}
				if (!resolveAxis(p_feature, profileFace)) {
					return false;
				}

				// A path that is broken at every whole turn keeps OCC from tripping over its own
				// start point, but a tapered helix has to be one piece or the solid comes out
				// invalid - which is the pair of cases FreeCAD's helix decides between. The angle
				// is read after normalizeParameters(), which is what fills it in for the modes
				// that do not take it.
				const double angle = HelixAngle(p_feature);
				const Part::TopoShape path = helixPath(
					p_feature,
					profileFace,
					std::abs(angle) < Precision::Confusion() ? 1.0 : 1000.0);
				if (path.isNull() || path.getShape().ShapeType() != TopAbs_WIRE) {
					CORE_ERROR(
						"{0}: the helix path could not be built", p_feature.GetName());
					return false;
				}

				// The sweep itself: a frenet pipe carrying the profile along the path, the same
				// call FreeCAD's helix makes.
				BRepOffsetAPI_MakePipe pipeMaker(
					TopoDS::Wire(path.getShape()),
					TopoDS::Face(profileFace.getShape()),
					GeomFill_IsFrenet,
					Standard_False);
				TopoDS_Shape swept = pipeMaker.Shape();
				if (swept.IsNull()) {
					CORE_ERROR(
						"{0}: the sweep along the helix came out empty",
						p_feature.GetName());
					return false;
				}
				BRepClass3d_SolidClassifier classifier(swept);
				classifier.PerformInfinitePoint(Precision::Confusion());
				if (classifier.State() == TopAbs_IN) {
					swept.Reverse();
				}

				// The tolerance the result is allowed: a helical sweep is an approximation, and
				// the fusion below needs it opened by this much to succeed - the same correction,
				// on the same scale, that FreeCAD applies.
				{
					Bnd_Box bounds;
					BRepBndLib::Add(path.getShape(), bounds);
					const double size = std::sqrt(bounds.SquareExtent());
					ShapeFix_ShapeTolerance toleranceFix;
					toleranceFix.LimitTolerance(
						swept, Precision::Confusion() * size * kTolerance);
				}
				// ...and a last try at making a valid solid out of it.
				if (swept.ShapeType() == TopAbs_SOLID) {
					ShapeFix_Solid solidFix;
					solidFix.Init(TopoDS::Solid(swept));
					if (solidFix.Perform()) {
						swept = solidFix.Solid();
					}
				}

				Part::TopoShape sweptShape;
				sweptShape.setShape(swept);
				if (sweptShape.isNull()) {
					CORE_ERROR("{0}: the helix came out empty", p_feature.GetName());
					return false;
				}
				p_feature.toolShape = sweptShape;
				// The preview is the material the helix adds or takes away, like the pad's
				// prism: the panel shows what is being built, not the result.
				p_feature.getPreviewShape() = sweptShape;

				Part::TopoShape result;
				if (!baseShape.isNull()) {
					if (addSubType == 0) {
						result = baseShape.makeElementFuse(sweptShape);
					}
					else {
						result = baseShape.makeElementCut(sweptShape);
					}
				}
				else {
					if (addSubType == 1) {
						CORE_ERROR(
							"{0}: the helix has no body to cut from",
							p_feature.GetName());
						return false;
					}
					result = sweptShape;
				}
				p_feature.setResultShape(result);
				return true;
			}
			catch (const Standard_Failure& e) {
				CORE_ERROR(
					"{0}: the helix failed: {1}",
					p_feature.GetName(),
					e.GetMessageString());
				return false;
			}
			catch (const Base::Exception& e) {
				CORE_ERROR(
					"{0}: the helix failed: {1}", p_feature.GetName(), e.what());
				return false;
			}
		}
	}
}
