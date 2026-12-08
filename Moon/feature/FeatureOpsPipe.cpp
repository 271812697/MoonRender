// The pipe, as an operation instead of a class.
//
// Same treatment as the fillet (see FeatureOpsFillet.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature whose row says "Pipe"
// or "PipeCut", and this file is what those types do. Its four parameters are row values, read
// and written through the functions below; the modes themselves live in feature/PipeMode.h and
// the path is the link row (FeatureData::spine, kept in step by MirrorLinks).

#include "TopoShape.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureKeys.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"
#include "feature/PipeMode.h"
#include "feature/SubShapeRef.h"
#include "Sketcher/SketcherObj.h"

#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepOffsetAPI_MakePipeShell.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>
#include <TopAbs.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_ListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Iterator.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>

#include <string>
#include <vector>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;

			/** The first wire of a shape, whichever way it is nested (a sketch hands its wire
			 * over on its own, a compound wraps it).
			 *
			 * A closed sketch curve is no wire any more: its closed wire became the outer wire
			 * of a face (see SketcherObj::makeDone). A path sketch of a circle is therefore a
			 * face now, and its outline is the path. */
			TopoDS_Wire firstWireOf(const TopoDS_Shape& p_shape)
			{
				if (p_shape.IsNull()) {
					return TopoDS_Wire();
				}
				if (p_shape.ShapeType() == TopAbs_WIRE) {
					return TopoDS::Wire(p_shape);
				}
				// The wires that are not inside a face first: those are the open curves of a
				// sketch, and a path is one of them unless all the sketch draws is a closed
				// outline.
				for (TopoDS_Iterator it(p_shape); it.More(); it.Next()) {
					if (it.Value().ShapeType() == TopAbs_WIRE) {
						return TopoDS::Wire(it.Value());
					}
				}
				for (TopoDS_Iterator it(p_shape); it.More(); it.Next()) {
					if (it.Value().ShapeType() == TopAbs_FACE) {
						const TopoDS_Wire outline
							= BRepTools::OuterWire(TopoDS::Face(it.Value()));
						if (!outline.IsNull()) {
							return outline;
						}
					}
				}
				if (p_shape.ShapeType() == TopAbs_FACE) {
					return BRepTools::OuterWire(TopoDS::Face(p_shape));
				}
				for (TopExp_Explorer explorer(p_shape, TopAbs_WIRE);
					explorer.More();
					explorer.Next()) {
					return TopoDS::Wire(explorer.Current());
				}
				return TopoDS_Wire();
			}

			/** The cap that closes one end of a sweep.
			 *
			 * It is made of the end wires of *every* pipe the profile was swept with: with a
			 * profile that has a hole that is the outer wire and the hole wire together, and
			 * the face maker (the same "bullseye" the pad's profile uses) drills the one into
			 * the other - so the cap is an annulus rather than a disc, and the hole goes
			 * through the swept solid. */
			Part::TopoShape makeEndCap(const std::vector<TopoDS_Shape>& p_wires)
			{
				std::vector<Part::TopoShape> wireShapes;
				wireShapes.reserve(p_wires.size());
				for (const TopoDS_Shape& wire : p_wires) {
					if (wire.IsNull()) {
						continue;
					}
					Part::TopoShape wireShape;
					wireShape.setShape(wire);
					wireShapes.push_back(wireShape);
				}
				if (wireShapes.empty()) {
					return Part::TopoShape();
				}
				Part::TopoShape wires;
				wires.makeElementCompound(
					wireShapes,
					nullptr,
					Part::TopoShape::SingleShapeCompoundCreationPolicy::returnShape);
				if (wires.isNull()) {
					return Part::TopoShape();
				}
				return wires.makeElementFace(nullptr, "Part::FaceMakerBullseye");
			}

			/// The face the profile is: a sketch's face, or - the way a pad built on the body
			/// below works - a face picked on the shape below. Both come from ProfileFace(),
			/// which is where that lookup lives (a pipe used to keep its own sketch-only copy
			/// of it, and so lost the picked face with the S5 migration).
			Part::TopoShape resolveProfileShape(Feature& p_feature)
			{
				return ProfileFace(p_feature);
			}

			/** The path, as one wire: the references the feature holds resolved against the
			 * spine feature, or the whole shape of it when there are none. */
			Part::TopoShape resolveSpineWire(Feature& p_feature)
			{
				Feature* spine = PipeSpine(p_feature);
				if (spine == nullptr) {
					return Part::TopoShape();
				}
				const std::vector<std::string>& references = p_feature.getSubValues();
				if (references.empty()) {
					// No reference: the whole shape of the spine feature is the path, which is
					// what picking a path sketch means (the way FreeCAD reads a sketch handed
					// to it as the spine).
					const Part::TopoShape whole = spine->getWorldTopoShape();
					Part::TopoShape wire;
					const TopoDS_Wire first = firstWireOf(whole.getShape());
					if (!first.IsNull()) {
						wire.setShape(first);
					}
					return wire;
				}

				// The references name the part of that feature the path is (an edge of the
				// body, the curves of a sketch): they are resolved against the spine feature,
				// not against the shape this pipe is built on.
				BRepBuilderAPI_MakeWire wireMaker;
				std::vector<std::vector<std::string>>& names = p_feature.referenceNames();
				if (names.size() < references.size()) {
					names.resize(references.size());
				}
				for (int i = 0; i < static_cast<int>(references.size()); ++i) {
					Part::TopoShape resolved = ResolveSubShapeRef(
						*spine, references[i], names[i], p_feature.GetName());
					if (resolved.isNull()) {
						continue;
					}
					const TopoDS_Shape& shape = resolved.getShape();
					if (shape.ShapeType() == TopAbs_EDGE) {
						wireMaker.Add(TopoDS::Edge(shape));
					}
					else {
						const TopoDS_Wire wire = firstWireOf(shape);
						if (!wire.IsNull()) {
							wireMaker.Add(wire);
						}
					}
				}
				if (!wireMaker.IsDone()) {
					return Part::TopoShape();
				}
				Part::TopoShape wire;
				wire.setShape(wireMaker.Wire());
				return wire;
			}
		}

		void CreatePipe(Feature& p_feature, int p_addSubType)
		{
			// The parameters are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A key
			// that is already there is left alone (a document being read fills the row in right
			// after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				// This one is an argument, not a default: it is what tells an additive pipe from
				// a subtractive one, so it is always written.
				data->SetInteger(FeatureKeys::kAddSubType, p_addSubType);
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has(FeatureKeys::kMode)) {
					data->SetInteger(FeatureKeys::kMode, static_cast<int>(PipeMode::Standard));
				}
				if (!has(FeatureKeys::kTransition)) {
					data->SetInteger(
						FeatureKeys::kTransition, static_cast<int>(PipeTransition::Transformed));
				}
				if (!has(FeatureKeys::kBinormal)) {
					data->SetVector(FeatureKeys::kBinormal, Maths::FVector3(0.0f, 0.0f, 1.0f));
				}
			}
		}

		int PipeAddSubType(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr ? data->Integer(FeatureKeys::kAddSubType, 0) : 0;
		}

		void SetPipeAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger(FeatureKeys::kAddSubType, p_add_sub_type);
			}
		}

		bool PipeIsSubtractive(Feature const& p_feature)
		{
			// What PipeFeature::isToolSubtractive() answered: a subtractive pipe is a groove,
			// and a pattern of one cuts rather than fuses.
			return PipeAddSubType(p_feature) == 1;
		}

		PipeMode PipeModeOf(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			const int value = data != nullptr
				? data->Integer(FeatureKeys::kMode, static_cast<int>(PipeMode::Standard))
				: static_cast<int>(PipeMode::Standard);
			return static_cast<PipeMode>(value);
		}

		void SetPipeMode(Feature& p_feature, PipeMode p_mode)
		{
			if (FeatureData* data = p_feature.Data()) {
				// Kept as a number: the document writes the name (PipeModeName), and the row
				// holds what the name stands for.
				data->SetInteger(FeatureKeys::kMode, static_cast<int>(p_mode));
			}
		}

		PipeTransition PipeTransitionOf(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			const int value = data != nullptr
				? data->Integer(FeatureKeys::kTransition, static_cast<int>(PipeTransition::Transformed))
				: static_cast<int>(PipeTransition::Transformed);
			return static_cast<PipeTransition>(value);
		}

		void SetPipeTransition(Feature& p_feature, PipeTransition p_transition)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger(FeatureKeys::kTransition, static_cast<int>(p_transition));
			}
		}

		Maths::FVector3 PipeBinormal(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Vector(FeatureKeys::kBinormal, Maths::FVector3(0.0f, 0.0f, 1.0f))
				: Maths::FVector3(0.0f, 0.0f, 1.0f);
		}

		void SetPipeBinormal(Feature& p_feature, const Maths::FVector3& p_binormal)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetVector(FeatureKeys::kBinormal, p_binormal);
			}
		}

		Feature* PipeSpine(Feature& p_feature)
		{
			// The path is a link: an entity in the row (FeatureData::spine).
			if (FeatureData* data = p_feature.Data()) {
				if (!data->spine.isNull()) {
					if (Feature* spine = ResolveLinkIn(p_feature, data->spine)) {
						return spine;
					}
				}
			}
			return nullptr;
		}

		void SetPipeSpine(Feature& p_feature, Feature* p_spine)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->spine = p_spine != nullptr
					? p_spine->GetEntity() : ::Ecs::Entity{};
				// The link row follows the value, the same way it does for the profile and for
				// a pattern's originals.
				MirrorLinks(p_feature);
			}
		}

		bool ExecutePipe(Feature& p_feature)
		{
			// Read off the row once: this runs on every recompute of the chain.
			const int addSubType = PipeAddSubType(p_feature);
			const PipeMode mode = PipeModeOf(p_feature);
			const PipeTransition transition = PipeTransitionOf(p_feature);
			const Maths::FVector3 binormal = PipeBinormal(p_feature);
			try {
				// The body this pipe grows out of, or the groove it cuts: the base itself, or
				// the first solid below it when the base is the profile sketch (see
				// BaseSolidShape).
				Part::TopoShape baseShape = BaseSolidShape(p_feature);

				const Part::TopoShape profileFace = resolveProfileShape(p_feature);
				if (profileFace.isNull()
					|| profileFace.getShape().ShapeType() != TopAbs_FACE) {
					CORE_ERROR(
						"{0}: it has no profile sketch with a closed profile to sweep",
						p_feature.GetName());
					return false;
				}
				const Part::TopoShape spineShape = resolveSpineWire(p_feature);
				if (spineShape.isNull()
					|| spineShape.getShape().ShapeType() != TopAbs_WIRE) {
					Feature* spine = PipeSpine(p_feature);
					if (spine == nullptr) {
						CORE_ERROR(
							"{0}: it has no path to sweep along - pick a path sketch, or an "
							"edge of the body below",
							p_feature.GetName());
					}
					else {
						// The path is configured, but its shape is not there: the chain is
						// rebuilt by walking the links, and this feature is reached from its
						// base before the path it was given has been rebuilt. The pass that
						// follows the document order does the work, so nothing is missing from
						// the document - saying "pick a path" here was misleading.
						CORE_WARN(
							"{0}: the shape of its path ({1}) is not built yet; this pass is "
							"skipped",
							p_feature.GetName(),
							spine->GetName());
					}
					return false;
				}

				// Every wire of the profile is swept by a pipe of its own.
				//
				// OCC's pipe carries *one* wire, and `Add()`ing several wires to it means "one
				// more section to morph into", not "one more boundary of this section" - which
				// is why a profile with a hole cannot be handed to a single pipe. FreeCAD's
				// pipe reads the same input the same way (its "wiresections"): the outer wire
				// is swept by one pipe, the hole by a second one, and the two shells plus the
				// two end caps are sewn together into the one solid below.
				std::vector<TopoDS_Wire> profileWires;
				for (TopExp_Explorer explorer(profileFace.getShape(), TopAbs_WIRE);
					explorer.More();
					explorer.Next()) {
					profileWires.push_back(TopoDS::Wire(explorer.Current()));
				}
				if (profileWires.empty()) {
					CORE_ERROR(
						"{0}: the profile has no wire to sweep", p_feature.GetName());
					return false;
				}

				std::vector<Part::TopoShape> shells;
				std::vector<TopoDS_Shape> frontWires;
				std::vector<TopoDS_Shape> backWires;
				bool endsOpen = false;
				for (const TopoDS_Wire& wire : profileWires) {
					// The sweep itself: OCC carries the wire along the path, and the mode and
					// transition decide how it is oriented and what happens at the corners of
					// the path - the same settings, and the same calls, as FreeCAD's pipe sets
					// up.
					BRepOffsetAPI_MakePipeShell pipeMaker(
						TopoDS::Wire(spineShape.getShape()));
					pipeMaker.SetTolerance(Precision::Confusion());
					switch (transition) {
					case PipeTransition::Transformed:
						pipeMaker.SetTransitionMode(BRepBuilderAPI_Transformed);
						break;
					case PipeTransition::RightCorner:
						pipeMaker.SetTransitionMode(BRepBuilderAPI_RightCorner);
						break;
					case PipeTransition::RoundCorner:
						pipeMaker.SetTransitionMode(BRepBuilderAPI_RoundCorner);
						break;
					}
					switch (mode) {
					case PipeMode::Standard:
						// The corrected Frenet trihedron, which is what the algorithm does
						// unless it is told otherwise.
						break;
					case PipeMode::Fixed:
						pipeMaker.SetMode(
							gp_Ax2(gp_Pnt(0, 0, 0), gp_Dir(0, 0, 1), gp_Dir(1, 0, 0)));
						break;
					case PipeMode::Frenet:
						pipeMaker.SetMode(true);
						break;
					case PipeMode::Binormal:
						pipeMaker.SetMode(gp_Dir(binormal.x, binormal.y, binormal.z));
						break;
					}
					pipeMaker.Add(wire, Standard_False, Standard_False);
					pipeMaker.Build();
					if (!pipeMaker.IsDone()) {
						CORE_ERROR(
							"{0}: the sweep could not be built along that path",
							p_feature.GetName());
						return false;
					}
					Part::TopoShape shell;
					shell.setShape(pipeMaker.Shape());
					if (shell.isNull()) {
						CORE_ERROR("{0}: the sweep came out empty", p_feature.GetName());
						return false;
					}
					shells.push_back(shell);
					if (!shell.getShape().Closed()) {
						// The pipe is open at its ends: the sections there are what the caps are
						// built from.
						endsOpen = true;
						TopTools_ListOfShape sections;
						pipeMaker.Simulate(2, sections);
						if (!sections.IsEmpty()) {
							frontWires.push_back(sections.First());
							backWires.push_back(sections.Last());
						}
					}
				}

				// The caps close the sweep; with a hole in the profile the two wires of the end
				// belong to the same face, which is what leaves the hole open.
				std::vector<Part::TopoShape> caps;
				if (endsOpen && !frontWires.empty()
					&& frontWires.size() == backWires.size()) {
					caps.push_back(makeEndCap(frontWires));
					caps.push_back(makeEndCap(backWires));
				}
				else if (endsOpen) {
					CORE_WARN(
						"{0}: the ends of the sweep could not be read, so it stays open there",
						p_feature.GetName());
				}

				// Sew the shells and the caps: what comes out is the closed boundary of the
				// swept solid (for a hole, one shell made of the outer surface, the hole's
				// surface and the two annular caps).
				BRepBuilderAPI_Sewing sewer(Precision::Confusion());
				for (const Part::TopoShape& shell : shells) {
					sewer.Add(shell.getShape());
				}
				for (const Part::TopoShape& cap : caps) {
					if (!cap.isNull()) {
						sewer.Add(cap.getShape());
					}
				}
				sewer.Perform();
				const TopoDS_Shape sewn = sewer.SewedShape();
				if (sewn.IsNull()) {
					CORE_ERROR(
						"{0}: the sweep did not sew into a closed shape",
						p_feature.GetName());
					return false;
				}

				// And out of that boundary, the solid itself. A shell that has the infinite
				// point inside it is inside out (the sweep of a hole comes out facing the other
				// way), which is what the classifier is asked - the same check FreeCAD's pipe
				// runs on its shells.
				std::vector<Part::TopoShape> solidParts;
				if (sewn.ShapeType() == TopAbs_SOLID) {
					Part::TopoShape single;
					single.setShape(sewn);
					solidParts.push_back(single);
				}
				else {
					Part::TopoShape sewnShape;
					sewnShape.setShape(sewn);
					for (Part::TopoShape& shellShape
						: sewnShape.getSubTopoShapes(TopAbs_SHELL)) {
						Part::TopoShape solid = shellShape.makeElementSolid();
						if (solid.isNull()) {
							continue;
						}
						BRepClass3d_SolidClassifier classifier(solid.getShape());
						classifier.PerformInfinitePoint(Precision::Confusion());
						if (classifier.State() == TopAbs_IN) {
							solid.setShape(solid.getShape().Reversed(), false);
						}
						solidParts.push_back(solid);
					}
				}
				if (solidParts.empty()) {
					CORE_ERROR(
						"{0}: the profile is not a closed wire, so the sweep has no solid "
						"to add",
						p_feature.GetName());
					return false;
				}

				Part::TopoShape swept = solidParts.front();
				for (int i = 1; i < static_cast<int>(solidParts.size()); ++i) {
					// A section of several separate regions sweeps into several solids: they
					// are one tool for the boolean below.
					swept = swept.makeElementFuse(solidParts[i]);
				}
				if (swept.isNull()) {
					CORE_ERROR("{0}: the sweep came out empty", p_feature.GetName());
					return false;
				}
				// The material it added or took away: what a pattern transforms.
				p_feature.toolShape = swept;
				// The preview is the material the pipe adds or takes away, like the pad's
				// prism: the panel shows what is being built, not the result.
				p_feature.getPreviewShape() = swept;

				Part::TopoShape result;
				if (!baseShape.isNull()) {
					if (addSubType == 0) {
						// The base goes in first, the same order the pad uses: the shape it
						// hands back is what lets the next feature merge with the result.
						result = baseShape.makeElementFuse(swept);
					}
					else {
						result = baseShape.makeElementCut(swept);
					}
				}
				else {
					if (addSubType == 1) {
						CORE_ERROR(
							"{0}: the pipe has no body to cut from",
							p_feature.GetName());
						return false;
					}
					result = swept;
				}
				p_feature.setResultShape(result);
				return true;
			}
			catch (const Standard_Failure& e) {
				CORE_ERROR(
					"{0}: the sweep failed: {1}",
					p_feature.GetName(),
					e.GetMessageString());
				return false;
			}
			catch (const Base::Exception& e) {
				CORE_ERROR(
					"{0}: the sweep failed: {1}", p_feature.GetName(), e.what());
				return false;
			}
		}
	}
}
