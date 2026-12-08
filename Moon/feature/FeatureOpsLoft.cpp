// The loft, as an operation instead of a class.
//
// Same treatment as the thickness and the datum line (see FeatureOpsThickness.cpp and stage
// "S5 wrap-up" of docs/FeatureRebuild.md): the object in the chain is a plain Feature whose
// row says "LoftFeature", and this file is what that type does. Its sections and its profile
// are links, read out of the rows here - and the body the feature belongs to is asked as well,
// because a task panel rolls features out of the scene while it is open.

#include "TopoShape.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinkData.h"
#include "feature/FeatureOps.h"
#include "feature/SubShapeRef.h"

#include <Core/SceneSystem/Scene.h>

#include <BRepBuilderAPI_Sewing.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <Precision.hxx>
#include <Standard_Failure.hxx>
#include <TopAbs.hxx>
#include <TopoDS.hxx>

#include <algorithm>
#include <string>
#include <vector>

namespace MOON
{
	namespace FeatureOps
	{
	namespace
	{
		/** The face that caps one end of a loft: the end wires of every skin the loft is
		 * made of, handed to the same face maker the pad and the pipe use - so a section
		 * with a hole comes out as an annulus and the hole runs through the loft. */
		Part::TopoShape capFromWires(const std::vector<Part::TopoShape>& p_wires)
		{
			std::vector<Part::TopoShape> wires;
			wires.reserve(p_wires.size());
			for (const Part::TopoShape& wire : p_wires) {
				if (!wire.isNull()) {
					wires.push_back(wire);
				}
			}
			if (wires.empty()) {
				return Part::TopoShape();
			}
			Part::TopoShape compound;
			compound.makeElementCompound(
				wires,
				nullptr,
				Part::TopoShape::SingleShapeCompoundCreationPolicy::returnShape);
			if (compound.isNull()) {
				return Part::TopoShape();
			}
			return compound.makeElementFace(nullptr, "Part::FaceMakerBullseye");
		}
	}

	void CreateLoft(Feature& p_feature, int p_addSubType)
	{
		// The parameters are written into the row rather than kept in members, so what the
		// feature builds with and what a document writes for it are the same numbers.
		if (FeatureData* data = p_feature.Data()) {
			// This one is an argument of the constructor, not a default: it is what tells
			// an additive loft from a subtractive one, so it is always written.
			data->SetInteger("addSubType", p_addSubType);
			const auto has = [data](const char* p_key) {
				return data->parameters.find(p_key) != data->parameters.end();
			};
			if (!has("ruled")) {
				data->SetFlag("ruled", false);
			}
			if (!has("closed")) {
				data->SetFlag("closed", false);
			}
		}
	}

	namespace
	{
		FeatureData const* Row(Feature const& p_feature)
		{
			return GetEcsContext.GetFeatureManager().Find(p_feature.GetEntity());
		}

		/** The feature a link entity names, or null when it is gone.
		 *
		 * By entity (FeatureOps::FeatureOfEntity), through the owner's own body first: a feature
		 * is its entity and its rows, and a task panel that rolls one back out of the scene
		 * (ShapeHelper::rollBackToBase) still leaves it in the chain. */
		Feature* ResolveIn(Feature& p_owner, ::Ecs::Entity p_entity)
		{
			if (p_entity.isNull()) {
				return nullptr;
			}
			if (FeatureBody* body = p_owner.getBody()) {
				if (Feature* feature = body->FeatureOfEntity(p_entity)) {
					return feature;
				}
			}
			return FeatureOfEntity(p_entity);
		}

		/// The feature the loft starts from (FeatureData::profile), or null.
		Feature* ProfileOf(Feature& p_feature)
		{
			FeatureData const* data = Row(p_feature);
			if (data == nullptr || data->profile.isNull()) {
				return nullptr;
			}
			return ResolveIn(p_feature, data->profile);
		}

		/// The sections after the profile (SectionsData), in the order they were given.
		std::vector<Feature*> SectionsOf(Feature& p_feature)
		{
			std::vector<Feature*> sections;
			if (SectionsData* row
				= GetEcsContext.GetSectionsManager().Find(p_feature.GetEntity())) {
				sections.reserve(row->sections.size());
				for (const ::Ecs::Entity entity : row->sections) {
					if (Feature* section = ResolveIn(p_feature, entity)) {
						sections.push_back(section);
					}
				}
			}
			return sections;
		}

		/// The profile first, then the sections - the order the loft walks them in.
		std::vector<Feature*> AllSections(Feature& p_feature)
		{
			std::vector<Feature*> all;
			if (Feature* profile = ProfileOf(p_feature)) {
				all.push_back(profile);
			}
			for (Feature* section : SectionsOf(p_feature)) {
				all.push_back(section);
			}
			return all;
		}

		std::vector<Part::TopoShape> SectionWires(
			Feature& p_feature,
			Feature& p_section,
			const std::vector<std::string>& p_names,
			int p_index)
		{
			const std::vector<std::string>& references = p_feature.getSubValues();
			Part::TopoShape shape;
			if (p_index >= 0 && p_index < static_cast<int>(references.size())
				&& !references[p_index].empty()) {
				// The section was picked as a part of that feature (a face, a closed edge):
				// the reference is resolved against it, exactly like a pipe's path.
				std::vector<std::string> names = p_names;
				shape = ResolveSubShapeRef(
					p_section, references[p_index], names, p_feature.GetName());
			}
			else {
				// The whole shape of the section, its pose applied - a sketch hands its
				// wires over here.
				shape = p_section.getWorldTopoShape();
			}
			if (shape.isNull()) {
				return {};
			}

			std::vector<Part::TopoShape> wires = shape.getSubTopoShapes(TopAbs_WIRE);
			if (wires.empty()) {
				// No wire in it: its free edges (the curves of an open sketch) are made into
				// wires, which is the fallback FreeCAD's loft takes as well.
				const std::vector<Part::TopoShape> edges
					= shape.getSubTopoShapes(TopAbs_EDGE, TopAbs_WIRE);
				if (!edges.empty()) {
					Part::TopoShape compound;
					compound.makeElementCompound(
						edges,
						nullptr,
						Part::TopoShape::SingleShapeCompoundCreationPolicy::returnShape);
					if (!compound.isNull()) {
						wires = compound.makeElementWires().getSubTopoShapes(TopAbs_WIRE);
					}
				}
			}
			if (wires.empty()) {
				// Still nothing: the section is a point, which is how a loft ends in a tip.
				wires = shape.getSubTopoShapes(TopAbs_VERTEX);
			}
			return wires;
		}
	}

	bool LoftIsSubtractive(Feature const& p_feature)
	{
		FeatureData const* data = Row(p_feature);
		return data != nullptr && data->Integer("addSubType", 0) == 1;
	}

	bool ExecuteLoft(Feature& p_feature)
	{
		// Read off the row once: this runs on every recompute of the chain.
		FeatureData const* data = Row(p_feature);
		const int addSubType = data != nullptr ? data->Integer("addSubType", 0) : 0;
		const bool ruled = data != nullptr && data->Flag("ruled", false);
		const bool closed = data != nullptr && data->Flag("closed", false);
		try {
			// The body this loft grows out of, or the cut it makes: the base itself, or the
			// first solid below it when the base is one of the section sketches (see
			// BaseSolidShape).
			Part::TopoShape baseShape = BaseSolidShape(p_feature);

			const std::vector<Feature*> all = AllSections(p_feature);
			if (all.size() < 2) {
				CORE_ERROR(
					"{0}: a loft needs at least two sections - the profile and one "
					"section to loft it through",
					p_feature.GetName());
				return false;
			}

			// The references live in the feature's own sub-value block: the i-th entry
			// belongs to the i-th section, the profile first (see the header).
			std::vector<std::vector<std::string>>& referenceNames
				= p_feature.referenceNames();
			if (referenceNames.size() < all.size()) {
				referenceNames.resize(all.size());
			}

			// Every section brings the same number of wires, so the loft is one skin per
			// wire index - a section with a hole gives the outer wire and the hole wire,
			// and each of them is lofted on its own and sewn with the rest below.
			std::vector<std::vector<Part::TopoShape>> wireSections;
			for (int i = 0; i < static_cast<int>(all.size()); ++i) {
				if (all[i] == nullptr) {
					CORE_ERROR("{0}: one of its sections is gone", p_feature.GetName());
					return false;
				}
				const std::vector<Part::TopoShape> wires
					= SectionWires(p_feature, *all[i], referenceNames[i], i);
				if (wires.empty()) {
					CORE_ERROR(
						"{0}: the section '{1}' has nothing to loft through",
						p_feature.GetName(),
						all[i]->GetName());
					return false;
				}
				if (wireSections.empty()) {
					wireSections.resize(wires.size());
				}
				else if (wireSections.size() != wires.size()) {
					CORE_ERROR(
						"{0}: every section needs the same amount of wires or vertices "
						"as the profile - '{1}' has {2}, the profile has {3}",
						p_feature.GetName(),
						all[i]->GetName(),
						wires.size(),
						wireSections.size());
					return false;
				}
				for (int w = 0; w < static_cast<int>(wires.size()); ++w) {
					wireSections[w].push_back(wires[w]);
				}
			}

			// A ring closes on itself, so it has no ends to cap - and it needs three
			// sections at least, which is what FreeCAD's loft checks as well.
			const bool ringClosed = closed && all.size() >= 3;

			std::vector<Part::TopoShape> shells;
			shells.reserve(wireSections.size());
			for (std::vector<Part::TopoShape>& sectionWiresForSkin : wireSections) {
				shells.push_back(Part::TopoShape().makeElementLoft(
					sectionWiresForSkin,
					Part::IsSolid::notSolid,
					ruled ? Part::IsRuled::ruled : Part::IsRuled::notRuled,
					ringClosed ? Part::IsClosed::closed : Part::IsClosed::notClosed));
				if (shells.back().isNull()) {
					CORE_ERROR("{0}: the loft could not be built through those sections", p_feature.GetName());
					return false;
				}
			}

			// The ends are capped, unless the loft runs in a ring or ends in a point.
			std::vector<Part::TopoShape> caps;
			if (!ringClosed) {
				const bool endsAreWires
					= wireSections[0].front().getShape().ShapeType() != TopAbs_VERTEX;
				if (endsAreWires) {
					std::vector<Part::TopoShape> frontWires;
					std::vector<Part::TopoShape> backWires;
					for (const std::vector<Part::TopoShape>& sectionWiresForSkin : wireSections) {
						frontWires.push_back(sectionWiresForSkin.front());
						backWires.push_back(sectionWiresForSkin.back());
					}
					caps.push_back(capFromWires(frontWires));
					caps.push_back(capFromWires(backWires));
				}
			}

			// Sew the skins and the caps: what comes out is the closed boundary of the
			// lofted solid.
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
				CORE_ERROR("{0}: the loft did not sew into a closed shape", p_feature.GetName());
				return false;
			}

			// And out of that boundary, the solid itself. A shell that has the infinite
			// point inside it is inside out, which is what the classifier is asked.
			std::vector<Part::TopoShape> solidParts;
			if (sewn.ShapeType() == TopAbs_SOLID) {
				Part::TopoShape single;
				single.setShape(sewn);
				solidParts.push_back(single);
			}
			else {
				Part::TopoShape sewnShape;
				sewnShape.setShape(sewn);
				for (Part::TopoShape& shellShape : sewnShape.getSubTopoShapes(TopAbs_SHELL)) {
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
					"{0}: the sections do not close a solid, so there is nothing to add",
					p_feature.GetName());
				return false;
			}

			Part::TopoShape lofted = solidParts.front();
			for (int i = 1; i < static_cast<int>(solidParts.size()); ++i) {
				// A section of several separate regions lofts into several solids: they
				// are one tool for the boolean below.
				lofted = lofted.makeElementFuse(solidParts[i]);
			}
			if (lofted.isNull()) {
				CORE_ERROR("{0}: the loft came out empty", p_feature.GetName());
				return false;
			}
			p_feature.toolShape = lofted;
			// The preview is the material the loft adds or takes away, like the pad's
			// prism: the panel shows what is being built, not the result.
			p_feature.getPreviewShape() = lofted;

			Part::TopoShape result;
			if (!baseShape.isNull()) {
				if (addSubType == 0) {
					result = baseShape.makeElementFuse(lofted);
				}
				else {
					result = baseShape.makeElementCut(lofted);
				}
			}
			else {
				if (addSubType == 1) {
					CORE_ERROR("{0}: the loft has no body to cut from", p_feature.GetName());
					return false;
				}
				result = lofted;
			}
			p_feature.setResultShape(result);
			return true;
		}
		catch (const Standard_Failure& e) {
			CORE_ERROR("{0}: the loft failed: {1}", p_feature.GetName(), e.GetMessageString());
			return false;
		}
		catch (const Base::Exception& e) {
			CORE_ERROR("{0}: the loft failed: {1}", p_feature.GetName(), e.what());
			return false;
		}
	}
	}
}
