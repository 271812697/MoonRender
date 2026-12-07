// The chamfer, as an operation instead of a class.
//
// Same treatment as the fillet (see FeatureOpsFillet.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature3D whose row says
// "ChamferFeature", and this file is what that type does. Its twelve parameters are read and
// written through the functions below, which the panels and the document use as well.

#include "TopoShape.h"
#include "TopoShapeOpCode.h"
#include "core/TopoNameDebug.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"

#include <BRepAlgo.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <Precision.hxx>
#include <ShapeFix_ShapeTolerance.hxx>
#include <TopTools_ListOfShape.hxx>

#include <algorithm>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;

			/// One of the four origin/dir vectors, which all default to the origin.
			Maths::FVector3 VectorOf(Feature const& p_feature, const char* p_key)
			{
				return detail::VectorOf(p_feature, p_key, Maths::FVector3(0.0f, 0.0f, 0.0f));
			}
		}

		void CreateChamfer(Feature& p_feature)
		{
			// The defaults are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A
			// key that is already there is left alone (a document being read fills the row in
			// right after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has("chamferType")) {
					data->SetInteger("chamferType", 0);
				}
				if (!has("size")) {
					data->SetNumber("size", 0.5);
				}
				if (!has("size2")) {
					data->SetNumber("size2", 0.5);
				}
				if (!has("angle")) {
					data->SetNumber("angle", 45.0);
				}
				if (!has("len")) {
					data->SetNumber("len", 0.0);
				}
				if (!has("flipDirection")) {
					data->SetFlag("flipDirection", false);
				}
				if (!has("useAllEdges")) {
					data->SetFlag("useAllEdges", false);
				}
				// Everything the chamfer removes is what the default assumes: a convex edge
				// is the common case, and a concave one overwrites this in the operation.
				if (!has("toolSubtractive")) {
					data->SetFlag("toolSubtractive", true);
				}
				// The four vectors below used to be uninitialized arrays that only the panel
				// ever wrote; the handles start at the origin rather than at whatever was in
				// memory.
				const Maths::FVector3 origin(0.0f, 0.0f, 0.0f);
				if (!has("origin1")) {
					data->SetVector("origin1", origin);
				}
				if (!has("origin2")) {
					data->SetVector("origin2", origin);
				}
				if (!has("dir1")) {
					data->SetVector("dir1", origin);
				}
				if (!has("dir2")) {
					data->SetVector("dir2", origin);
				}
			}
		}

		int ChamferType(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr ? data->Integer("chamferType", 0) : 0;
		}

		void SetChamferType(Feature& p_feature, int p_chamfer_type)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("chamferType", p_chamfer_type);
			}
		}

		float ChamferSize(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("size", 0.5) : 0.5);
		}

		void SetChamferSize(Feature& p_feature, float p_size)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("size", static_cast<double>(p_size));
			}
		}

		float ChamferSize2(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("size2", 0.5) : 0.5);
		}

		void SetChamferSize2(Feature& p_feature, float p_size2)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("size2", static_cast<double>(p_size2));
			}
		}

		float ChamferAngle(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("angle", 45.0) : 45.0);
		}

		void SetChamferAngle(Feature& p_feature, float p_angle)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("angle", static_cast<double>(p_angle));
			}
		}

		float ChamferLen(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("len", 0.0) : 0.0);
		}

		void SetChamferLen(Feature& p_feature, float p_len)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("len", static_cast<double>(p_len));
			}
		}

		bool ChamferFlipDirection(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr && data->Flag("flipDirection", false);
		}

		void SetChamferFlipDirection(Feature& p_feature, bool p_flip_direction)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("flipDirection", p_flip_direction);
			}
		}

		bool ChamferUseAllEdges(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr && data->Flag("useAllEdges", false);
		}

		void SetChamferUseAllEdges(Feature& p_feature, bool p_use_all_edges)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("useAllEdges", p_use_all_edges);
			}
		}

		bool ChamferToolSubtractive(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data == nullptr || data->Flag("toolSubtractive", true);
		}

		void SetChamferToolSubtractive(Feature& p_feature, bool p_tool_subtractive)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("toolSubtractive", p_tool_subtractive);
			}
		}

		Maths::FVector3 ChamferOrigin1(Feature const& p_feature)
		{
			return VectorOf(p_feature, "origin1");
		}

		void SetChamferOrigin1(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			SetVectorOf(p_feature, "origin1", p_origin);
		}

		Maths::FVector3 ChamferDir1(Feature const& p_feature)
		{
			return VectorOf(p_feature, "dir1");
		}

		void SetChamferDir1(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			SetVectorOf(p_feature, "dir1", p_dir);
		}

		Maths::FVector3 ChamferOrigin2(Feature const& p_feature)
		{
			return VectorOf(p_feature, "origin2");
		}

		void SetChamferOrigin2(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			SetVectorOf(p_feature, "origin2", p_origin);
		}

		Maths::FVector3 ChamferDir2(Feature const& p_feature)
		{
			return VectorOf(p_feature, "dir2");
		}

		void SetChamferDir2(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			SetVectorOf(p_feature, "dir2", p_dir);
		}

	bool ExecuteChamfer(Feature& p_feature) {
		// Read off the row once: this runs on every recompute of the chain, and the task
		// panel even re-runs it in a loop while it shrinks the size.
		const int chamferType = ChamferType(p_feature);
		const float size = ChamferSize(p_feature);
		const float size2 = ChamferSize2(p_feature);
		const float angle = ChamferAngle(p_feature);
		const bool flipDirection = ChamferFlipDirection(p_feature);
		const bool useAllEdges = ChamferUseAllEdges(p_feature);
		// Same guard as the fillet: resolving a reference can throw Base::Exception
		// when the shape below this feature no longer has the element the reference
		// names, and an exception that leaves execute() terminates the application.
		Part::TopoShape baseShape;
		std::vector<Part::TopoShape> baseEdge;
		try {
			baseShape = p_feature.getBaseTopoShape();
			baseEdge = p_feature.getBaseTopoEdgeShapes();
		}
		catch (Base::Exception& e) {
			CORE_ERROR("[Chamfer] {0}: {1}", p_feature.GetName(), e.what());
			return false;
		}
		catch (Standard_Failure& e) {
			CORE_ERROR("[Chamfer] {0}: {1}", p_feature.GetName(), e.GetMessageString());
			return false;
		}
		std::vector<Part::TopoShape> edges =
			useAllEdges ? baseShape.getSubTopoShapes(TopAbs_EDGE) : baseEdge;

		// Parameter validation (mirrors FreeCAD PartDesign::Chamfer).
		if (size <= 0.f) {
			CORE_ERROR("Chamfer: Size must be greater than zero");
			return false;
		}
		if (chamferType == 1 && size2 <= 0.f) {
			CORE_ERROR("Chamfer: Size2 must be greater than zero");
			return false;
		}
		if (chamferType == 2 && (angle <= 0.f || angle >= 180.f)) {
			CORE_ERROR("Chamfer: Angle must be greater than 0 and less than 180");
			return false;
		}

		try {
			Part::TopoShape resShape(0);
			resShape.makeElementChamfer(
				baseShape,
				edges,
				static_cast<Part::ChamferType>(chamferType),
				size,
				chamferType == 2 ? angle : size2,   // FreeCAD passes angle as the second radius
				// Tags the names of the chamfer faces/edges with the operation.
				Part::OpCodes::Chamfer,
				flipDirection ? Part::Flip::flip : Part::Flip::none
			);
			LogTopoElementNames(resShape, "chamfer");

			TopTools_ListOfShape aLarg;
			aLarg.Append(baseShape.getShape());
			if (!BRepAlgo::IsValid(aLarg, resShape.getShape(), Standard_False, Standard_False)) {
				ShapeFix_ShapeTolerance aSFT;
				aSFT.LimitTolerance(
					resShape.getShape(),
					Precision::Confusion(),
					Precision::Confusion(),
					TopAbs_SHAPE
				);
			}

			// Keep the mapped names: a feature stacked on this chamfer resolves its
			// own references against them.
			p_feature.setResultShape(resShape);

			// Determine the preview cut direction by comparing volumes: a chamfer
			// on a convex edge removes material (res smaller), on a concave edge it
			// adds material (res larger).
			GProp_GProps baseProps;
			GProp_GProps resProps;
			BRepGProp::VolumeProperties(baseShape.getShape(), baseProps);
			BRepGProp::VolumeProperties(resShape.getShape(), resProps);
			const double baseVol = baseProps.Mass();
			const double resVol = resProps.Mass();
			const double tol = 1e-7 * std::max(baseVol, 1.0);
			// The sliver of material that went away, or the one that was added on a
			// concave edge: that is the material of this feature, and what a pattern
			// in its "feature" mode repeats.
			Part::TopoShape removedPart;
			Part::TopoShape addedPart;
			if (resVol < baseVol - tol) {
				removedPart = baseShape.makeElementCut(resShape);
			}
			else if (resVol > baseVol + tol) {
				addedPart = resShape.makeElementCut(baseShape);
			}
			else {
				removedPart = baseShape.makeElementCut(resShape);
				if (removedPart.isNull() || removedPart.isEmpty()) {
					removedPart = Part::TopoShape();
					addedPart = resShape.makeElementCut(baseShape);
				}
			}
			const bool subtractive = !removedPart.isNull();
			SetChamferToolSubtractive(p_feature, subtractive);
			p_feature.toolShape = subtractive ? removedPart : addedPart;
			p_feature.getPreviewShape() = p_feature.toolShape;
			return true;
		}
		catch (Standard_Failure& e) {
			CORE_ERROR("[Chamfer] {0}: {1}", p_feature.GetName(), e.GetMessageString());
			return false;
		}
		catch (Base::Exception& e) {
			CORE_ERROR("[Chamfer] {0}: {1}", p_feature.GetName(), e.what());
			return false;
		}
		catch (const std::exception& e) {
			CORE_ERROR("[Chamfer] {0}: {1}", p_feature.GetName(), e.what());
			return false;
		}
	}

	bool ChamferIsSubtractive(Feature const& p_feature)
	{
		return ChamferToolSubtractive(p_feature);
	}
	}
}
