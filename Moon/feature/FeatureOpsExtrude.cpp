// The pad (an extrusion of a profile), as an operation instead of a class.
//
// Same treatment as the pipe (see FeatureOpsPipe.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature whose row says "Pad" or
// "Pocket", and this file is what those types do. Its seven parameters are row values read and
// written through the functions below; the direction is the geometry row and the "up to face"
// reference is the link row (UpToFaceData).

#include "TopoShape.h"

#include "core/EcsContext.h"
#include "core/TopoNameDebug.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureKeys.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"
#include "feature/SubShapeRef.h"

#include "App/ExtrusionHelper.h"
#include "TopoShapeOpCode.h"

#include <Precision.hxx>
#include <TopAbs.hxx>
#include <TopExp_Explorer.hxx>
#include <gp_Dir.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>
#include <tracy/Tracy.hpp>

#include <cmath>
#include <numbers>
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
		}

		void CreateExtrude(Feature& p_feature, int p_addSubType)
		{
			// The defaults are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A
			// key that is already there is left alone (a document being read fills the row in
			// right after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				// This one is an argument, not a default: it is what tells a pad from a pocket.
				data->SetInteger(FeatureKeys::kAddSubType, p_addSubType);
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has(FeatureKeys::kLengthForward)) {
					data->SetNumber(FeatureKeys::kLengthForward, 10.0);
				}
				if (!has(FeatureKeys::kAngleForward)) {
					data->SetNumber(FeatureKeys::kAngleForward, 0.0);
				}
				if (!has(FeatureKeys::kLengthRev)) {
					data->SetNumber(FeatureKeys::kLengthRev, 10.0);
				}
				if (!has(FeatureKeys::kAngleRev)) {
					data->SetNumber(FeatureKeys::kAngleRev, 0.0);
				}
				// 0 forward, 1 reversed, 2 both ways, 3 symmetric.
				if (!has(FeatureKeys::kDirType)) {
					data->SetInteger(FeatureKeys::kDirType, 0);
				}
				// 0 length, 1 through all, 2 up to face.
				if (!has(FeatureKeys::kExtrudeType)) {
					data->SetInteger(FeatureKeys::kExtrudeType, 0);
				}
			}
		}

		float ExtrudeLengthForward(Feature const& p_feature)
		{
			return static_cast<float>(NumberOf(p_feature, FeatureKeys::kLengthForward, 10.0));
		}

		void SetExtrudeLengthForward(Feature& p_feature, float p_length)
		{
			SetNumberOf(p_feature, FeatureKeys::kLengthForward, static_cast<double>(p_length));
		}

		double ExtrudeAngleForward(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kAngleForward, 0.0);
		}

		void SetExtrudeAngleForward(Feature& p_feature, double p_angle)
		{
			SetNumberOf(p_feature, FeatureKeys::kAngleForward, p_angle);
		}

		double ExtrudeLengthRev(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kLengthRev, 10.0);
		}

		void SetExtrudeLengthRev(Feature& p_feature, double p_length)
		{
			SetNumberOf(p_feature, FeatureKeys::kLengthRev, p_length);
		}

		double ExtrudeAngleRev(Feature const& p_feature)
		{
			return NumberOf(p_feature, FeatureKeys::kAngleRev, 0.0);
		}

		void SetExtrudeAngleRev(Feature& p_feature, double p_angle)
		{
			SetNumberOf(p_feature, FeatureKeys::kAngleRev, p_angle);
		}

		int ExtrudeDirType(Feature const& p_feature)
		{
			return IntOf(p_feature, FeatureKeys::kDirType, 0);
		}

		void SetExtrudeDirType(Feature& p_feature, int p_dir_type)
		{
			SetIntOf(p_feature, FeatureKeys::kDirType, p_dir_type);
		}

		int ExtrudeTypeOf(Feature const& p_feature)
		{
			return IntOf(p_feature, FeatureKeys::kExtrudeType, 0);
		}

		void SetExtrudeTypeOf(Feature& p_feature, int p_extrude_type)
		{
			SetIntOf(p_feature, FeatureKeys::kExtrudeType, p_extrude_type);
		}

		int ExtrudeAddSubType(Feature const& p_feature)
		{
			return IntOf(p_feature, FeatureKeys::kAddSubType, 0);
		}

		void SetExtrudeAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			SetIntOf(p_feature, FeatureKeys::kAddSubType, p_add_sub_type);
		}

		bool ExtrudeIsSubtractive(Feature const& p_feature)
		{
			// What ExtrudeFeature::isToolSubtractive() answered: a pocket takes its prism away,
			// and a pattern of one has to cut it out of the base rather than fuse it in.
			return ExtrudeAddSubType(p_feature) == 1;
		}

		Feature* ExtrudeUpToFaceFeature(Feature& p_feature)
		{
			UpToFaceData* row
				= GetEcsContext.GetUpToFaceManager().Find(p_feature.GetEntity());
			if (row == nullptr || row->feature.isNull()) {
				return nullptr;
			}
			return ResolveLinkIn(p_feature, row->feature);
		}

		std::string ExtrudeUpToFaceReference(Feature const& p_feature)
		{
			UpToFaceData* row
				= GetEcsContext.GetUpToFaceManager().Find(p_feature.GetEntity());
			return row != nullptr ? row->reference : std::string();
		}

		std::vector<std::string> ExtrudeUpToFaceNames(Feature const& p_feature)
		{
			UpToFaceData* row
				= GetEcsContext.GetUpToFaceManager().Find(p_feature.GetEntity());
			return row != nullptr ? row->names : std::vector<std::string>();
		}

		void SetExtrudeUpToFaceTarget(
			Feature& p_feature,
			Feature* p_target,
			const std::string& p_reference,
			const std::vector<std::string>& p_names)
		{
			EcsManager<UpToFaceData>& manager = GetEcsContext.GetUpToFaceManager();
			if (!manager.HasComponent(p_feature.GetEntity())) {
				manager.Create(p_feature.GetEntity());
			}
			if (UpToFaceData* row = manager.Find(p_feature.GetEntity())) {
				row->feature = p_target != nullptr ? p_target->GetEntity() : ::Ecs::Entity{};
				row->reference = p_reference;
				row->names = p_names;
			}
		}

		void ApplyExtrudeUpToFace(
			Feature& p_feature,
			const Part::TopoShape& p_picked,
			Feature* p_target,
			const std::string& p_reference)
		{
			// Records a picked face and resolves it once: the preview can then be built right
			// away, and the mapped names of the face are known, which is what makes the
			// reference survive a recompute and a save.
			if (p_reference.empty()) {
				SetExtrudeUpToFaceTarget(p_feature, nullptr, std::string(), {});
				return;
			}

			// The names the picked face is known by: they are what a lookup in another shape
			// matches, which is what makes it possible to take the same face from the shape
			// below. A pick that comes from the preview carries no feature of its own, and the
			// preview is built the same way this feature is, so its own shape is the next best
			// place to read the names from.
			Feature* nameSource = p_target != nullptr ? p_target : &p_feature;
			std::vector<std::string> names;
			CaptureSubShapeNames(
				nameSource->getWorldTopoShape(), p_reference, names);
			CORE_INFO(
				"[UpToFace] {0}: '{1}' picked on '{2}'",
				p_feature.GetName(),
				p_reference,
				p_target != nullptr ? p_target->GetName() : "<preview>");

			if (p_target != nullptr && p_target != &p_feature) {
				// Resolving here does two things at once: the preview has a face to extrude
				// to, and the mapped names of that face are captured, so the reference can be
				// re-resolved later and written to a document as a name rather than as a
				// position in an enumeration.
				std::vector<std::string> resolvedNames = names;
				Part::TopoShape resolved = ResolveSubShapeRef(
					*p_target, p_reference, resolvedNames, p_feature.GetName());
				if (!resolved.isNull()) {
					SetExtrudeUpToFaceTarget(
						p_feature, p_target, p_reference, resolvedNames);
					return;
				}
			}

			// Nothing that can be written down: the face stays for this session only, and a
			// document says out loud that it cannot be carried.
			SetExtrudeUpToFaceTarget(p_feature, nullptr, std::string(), {});
			CORE_WARN(
				"{0}: the face picked for 'up to face' ({1}) cannot be tied to the shape "
				"this pad is built on - it is not the same face there; pick a face of the "
				"body below",
				p_feature.GetName(),
				p_reference);
		}

		bool ExecuteExtrude(Feature& p_feature)
		{
			// Read off the row once: this runs on every recompute of the chain.
			const int addSubType = ExtrudeAddSubType(p_feature);
			const int dirType = ExtrudeDirType(p_feature);
			const int extrudeType = ExtrudeTypeOf(p_feature);
			const float lengthForward = ExtrudeLengthForward(p_feature);
			const double angleForward = ExtrudeAngleForward(p_feature);
			const double lengthRev = ExtrudeLengthRev(p_feature);
			const double angleRev = ExtrudeAngleRev(p_feature);
			try {
				Part::TopoShape face = ProfileFace(p_feature);
				if (face.isNull()) {
					// ProfileFace said why (no sketch, no sub-shape of the base, or a vertex):
					// a prism made from an empty profile only throws a "Null shape" from the
					// kernel, which points at the wrong place.
					return false;
				}
				// The shape this pad grows out of, or cuts into. The base is normally the body
				// below it (a face of it was picked), but a pad made from a sketch has that
				// sketch as its base - the sketch is the profile - and a sketch's shape is a
				// face, not material. The body the sketch was drawn on is further down the
				// chain, and that is what the boolean needs: BaseSolidShape() walks to it, and
				// answers with nothing for a first pad on a sketch that has no body below.
				Part::TopoShape baseShape = BaseSolidShape(p_feature);

				// The face the pad extrudes to, when it has one. The reference is resolved
				// again here, so a recompute (or a document that was just read back) extrudes
				// to the face at the place it is in now. A reference taken on this feature's
				// own shape - which is what picking a face of the body while this pad was
				// already built comes down to - can only mean the matching face of the shape
				// below.
				Part::TopoShape upToFace;
				std::string upToFaceRef;
				if (extrudeType == 2) {
					upToFaceRef = ExtrudeUpToFaceReference(p_feature);
					if (!upToFaceRef.empty()) {
						Feature* owner = ExtrudeUpToFaceFeature(p_feature);
						std::vector<std::string> names
							= ExtrudeUpToFaceNames(p_feature);
						Feature* source
							= owner == &p_feature ? p_feature.getBaseFeature() : owner;
						if (source != nullptr) {
							upToFace = ResolveSubShapeRef(
								*source, upToFaceRef, names, p_feature.GetName());
							if (!upToFace.isNull()) {
								SetExtrudeUpToFaceTarget(
									p_feature, source, upToFaceRef, names);
							}
						}
						if (upToFace.isNull()) {
							CORE_WARN(
								"{0}: the face it is padded up to ('{1}') could not be "
								"resolved any more; the length is used instead",
								p_feature.GetName(),
								upToFaceRef);
						}
					}
				}

				Part::ExtrusionParameters params;
				params.taperAngleFwd = angleForward * std::numbers::pi / 180.0;
				params.innerWireTaper = Part::InnerWireTaper::SameAsOuter;
				params.dir = ExtrudeDirection(p_feature);
				params.solid = true;
				params.lengthFwd = lengthForward;
				if (dirType == 1) {
					params.lengthFwd *= -1;
					// ExtrusionHelper computes the taper offset as tan(angle) * length, so
					// negating the length would also negate the offset and turn an inward taper
					// into an outward one. Negating the angle as well keeps the reversed prism
					// the mirror image of the forward one.
					params.taperAngleFwd *= -1;
				}
				else if (dirType == 2) {
					params.lengthRev = lengthRev;
					params.taperAngleRev = angleRev * std::numbers::pi / 180.0;
				}
				else if (dirType == 3) {
					params.lengthRev = params.lengthFwd;
					// taperAngleFwd is already in radians (see above); converting it a second
					// time shrank the symmetric side's taper to ~0.
					params.taperAngleRev = params.taperAngleFwd;
				}

				if (extrudeType == 2 && upToFace.isNull()) {
					// The length is used instead, and that is said out loud: a pad that cannot
					// reach its face is worth a line in the log, but taking the whole chain
					// down with it is not - everything built on this feature would come back
					// without a shape.
					if (!upToFaceRef.empty()) {
						CORE_ERROR(
							"{0}: pad up to face: the face '{1}' cannot be resolved any "
							"more, the length is used instead",
							p_feature.GetName(),
							upToFaceRef);
					}
					else {
						CORE_WARN(
							"{0}: pad up to face: no face was picked, the length is used "
							"instead",
							p_feature.GetName());
					}
				}

				Part::TopoShape prism;
				if (extrudeType == 2 && !upToFace.isNull()) {
					try {
						Part::TopoShape profileFace = face.hasSubShape(TopAbs_FACE)
							? face
							: face.makeElementFace(nullptr, "Part::FaceMakerBullseye");

						// The picked face can sit on either side of the sketch: the direction
						// only says which way the feature is built, not where the face was
						// picked. Take the sense from the geometry, the same way FreeCAD flips
						// the direction of an extrusion it cannot reach.
						gp_Dir prismDir(params.dir);
						Base::Vector3d profileCog;
						Base::Vector3d upToCog;
						if (face.getCenterOfGravity(profileCog)
							&& upToFace.getCenterOfGravity(upToCog)) {
							const gp_Vec toFace(
								upToCog.x - profileCog.x,
								upToCog.y - profileCog.y,
								upToCog.z - profileCog.z);
							if (toFace.Dot(gp_Vec(prismDir)) < 0.0) {
								prismDir.Reverse();
							}
						}

						// A pad gives the shape below to the algorithm as its base, so the
						// profile lies on one of its faces - which is the configuration
						// BRepFeat_MakePrism is written for. A pocket cuts the prism out of the
						// base afterwards, so it keeps the profile as the base.
						Part::TopoShape prismBase;
						if (addSubType == 0) {
							prismBase = baseShape;
						}

						// The support argument used to be the feature's own `supportShape`
						// member, which nothing ever assigned - an empty shape, which is what
						// is passed here, without the pretence of a member that is always null.
						prism = prism.makeElementPrismUntil(
							prismBase,
							profileFace,
							Part::TopoShape(),
							upToFace, prismDir, Part::TopoShape::PrismMode::None,
							true,
							Part::OpCodes::Extrude);
						if (prism.isNull()) {
							CORE_ERROR("Prim is Null");
							return false;
						}
						// What this feature adds or takes away is the prism, whatever the shape
						// it is fused with below turns out to be.
						p_feature.toolShape = prism;
						Part::TopoShape resShape;
						if (!baseShape.isNull()) {
							if (addSubType == 0) {
								// The base goes in first and the prism second, the way
								// PartDesign does it. The boolean is symmetric as a set
								// operation, but the shape it hands back is not: built with the
								// prism first, the fused body could no longer be merged by the
								// *next* pad, and that one came out as two solids.
								resShape = baseShape.makeElementFuse(prism);
							}
							else if (addSubType == 1) {
								resShape = baseShape.makeElementCut(prism);
							}
						}
						else {
							if (addSubType == 0) {
								resShape = prism;
							}
							else {
								// A pocket has nothing to cut from until it is given a base
								// shape. Reporting that beats handing an empty shape to the
								// features below, which would read as a shape that was lost.
								CORE_ERROR(
									"{0}: the pocket has no base shape to cut from",
									p_feature.GetName());
								return false;
							}
						}
						p_feature.setResultShape(resShape);
						LogTopoElementNames(resShape, "pad(up to face)");
						p_feature.getPreviewShape() = resShape;
						return true;
					}
					catch (const std::exception& e) {
						CORE_ERROR(
							"{0}: up to face: {1}", p_feature.GetName(), e.what());
						return false;
					}
				}

				try {
					// Without a taper angle the whole profile is one prism, the way FreeCAD's
					// pad does it: the sides come out as analytic surfaces (planes and
					// cylinders) instead of the B-splines a loft leaves behind, and the holes of
					// the profile are carried by the face itself instead of being lofted one by
					// one and cut away. Only a taper angle needs the draft path, where every
					// wire - the outer one and the inner ones that become the holes - is lofted
					// on its own.
					const bool hasTaper
						= std::fabs(params.taperAngleFwd) > Precision::Angular()
						|| std::fabs(params.taperAngleRev) > Precision::Angular();
					if (!hasTaper) {
						Part::TopoShape profile = face;
						if (params.solid && !profile.hasSubShape(TopAbs_FACE)) {
							profile = profile.makeElementFace(
								nullptr, params.faceMakerClass.c_str());
						}
						// A length behind the sketch is applied by moving the profile back and
						// extruding the total length, which is what keeps a symmetric or a two
						// sided pad centred on the sketch plane.
						if (std::fabs(params.lengthRev) > Precision::Confusion()) {
							gp_Trsf back;
							back.SetTranslation(gp_Vec(params.dir) * (-params.lengthRev));
							profile = profile.makeElementTransform(back);
						}
						prism = prism.makeElementPrism(
							profile,
							gp_Vec(params.dir) * (params.lengthFwd + params.lengthRev));
					}
					else {
						std::vector<Part::TopoShape> drafts;
						Part::ExtrusionHelper::makeElementDraft(
							params,
							face,
							drafts, App::StringHasherRef());
						if (drafts.empty()) {
							return false;
						}
						// One draft is the prism itself (makeElementCompound hands a single
						// shape back untouched), several drafts become one compound whose child
						// maps repeat the names of the drafts. Either way the result is named
						// after the drafts and gets no level of its own.
						//
						// That is the point of going through this one call: while the single
						// wire case was tagged with mapSubElement(..., Extrude) and the several
						// wire case passed the extrude code as the compound's postfix, the very
						// same edge of the pad was named differently for one wire and for two,
						// so a fillet that had recorded the first spelling stopped finding it,
						// fell back to its index and filleted the solid the second wire produced.
						prism.makeElementCompound(
							drafts,
							nullptr,
							Part::TopoShape::SingleShapeCompoundCreationPolicy::returnShape);
					}
					// The profile is dumped only when it is a sketch's face: a profile that came
					// from the body below (a face or an edge picked on it) is a sub-shape of that
					// shape and keeps its names in the shape it was taken from instead of
					// carrying a map of its own, so the dump would only warn about a map it is
					// never supposed to have.
					if (GetProfile(p_feature) != nullptr) {
						LogTopoElementNames(face, "profile");
					}
					LogTopoElementNames(prism, "prism");
					p_feature.getPreviewShape() = prism;
					// The prism is this feature's own material, whatever it is fused with or cut
					// from below.
					p_feature.toolShape = prism;
					Part::TopoShape resShape;
					if (!baseShape.isNull()) {
						if (addSubType == 0) {
							// Base first, prism second - see the note in the up-to-face branch
							// above: the order decides whether the next pad can still merge with
							// this result.
							resShape = baseShape.makeElementFuse(prism);
						}
						else if (addSubType == 1) {
							resShape = baseShape.makeElementCut(prism);
						}
					}
					else {
						if (addSubType == 0) {
							resShape = prism;
						}
						else {
							CORE_ERROR(
								"{0}: the pocket has no base shape to cut from",
								p_feature.GetName());
							return false;
						}
					}
					if (resShape.isNull()) {
						// The boolean came back empty (a pocket that misses the body, a pad whose
						// prism does not meet it). Committing that would leave the feature - and
						// everything built on it - without a shape, which reads as "the model
						// disappeared"; keeping the previous shape and saying why is better.
						CORE_ERROR(
							"{0}: the {1} and the shape below it do not meet - nothing was "
							"built",
							p_feature.GetName(),
							addSubType == 0 ? "pad" : "pocket");
						return false;
					}
					p_feature.setResultShape(resShape);
					return true;
				}
				catch (Base::ValueError e) {
					CORE_ERROR(e.getMessage());
					return false;
				}
				catch (...) {
					CORE_ERROR("Unknow Exception throw");
					return false;
				}
			}
			catch (const std::exception& e) {
				CORE_ERROR("[Pad] {0}: {1}", p_feature.GetName(), e.what());
				return false;
			}
		}
	}
}
