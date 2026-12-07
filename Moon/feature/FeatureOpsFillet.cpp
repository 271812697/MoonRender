// The fillet, as an operation instead of a class.
//
// Same treatment as the thickness and the loft (see FeatureOpsThickness.cpp and stage
// "S5 wrap-up" of docs/FeatureRebuild.md): the object in the chain is a plain Feature3D whose
// row says "FilletFeature", and this file is what that type does. Its eight parameters are
// read and written through the small functions below, which the panels use too - one set of
// keys and defaults serves the operation, the two panels and the document.

#include "TopoShape.h"
#include "TopoShapeOpCode.h"
#include "core/TopoNameDebug.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgo.hxx>
#include <BRepClass3d_SolidClassifier.hxx>
#include <BRepGProp.hxx>
#include <BRepLProp_SLProps.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <GProp_GProps.hxx>
#include <GeomAbs_Shape.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <Precision.hxx>
#include <ShapeAnalysis_Surface.hxx>
#include <ShapeFix_ShapeTolerance.hxx>
#include <TopoDS.hxx>
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Vec.hxx>

#include <algorithm>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;
		}

		void CreateFillet(Feature& p_feature)
		{
			// The defaults are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A
			// key that is already there is left alone (a document being read fills the row in
			// right after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has("radius")) {
					data->SetNumber("radius", 0.5);
				}
				if (!has("len")) {
					data->SetNumber("len", 0.0);
				}
				if (!has("useAllEdges")) {
					data->SetFlag("useAllEdges", false);
				}
				// Everything the fillet removes is what the default assumes: a convex edge is
				// the common case, and a concave one overwrites this in the operation.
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

		float FilletRadius(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("radius", 0.5) : 0.5);
		}

		void SetFilletRadius(Feature& p_feature, float p_radius)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("radius", static_cast<double>(p_radius));
			}
		}

		float FilletLen(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("len", 0.0) : 0.0);
		}

		void SetFilletLen(Feature& p_feature, float p_len)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("len", static_cast<double>(p_len));
			}
		}

		bool FilletUseAllEdges(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr && data->Flag("useAllEdges", false);
		}

		void SetFilletUseAllEdges(Feature& p_feature, bool p_use_all_edges)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("useAllEdges", p_use_all_edges);
			}
		}

		bool FilletToolSubtractive(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data == nullptr || data->Flag("toolSubtractive", true);
		}

		void SetFilletToolSubtractive(Feature& p_feature, bool p_tool_subtractive)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("toolSubtractive", p_tool_subtractive);
			}
		}

		Maths::FVector3 FilletOrigin1(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Vector("origin1", Maths::FVector3(0.0f, 0.0f, 0.0f))
				: Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletOrigin1(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetVector("origin1", p_origin);
			}
		}

		Maths::FVector3 FilletDir1(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Vector("dir1", Maths::FVector3(0.0f, 0.0f, 0.0f))
				: Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletDir1(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetVector("dir1", p_dir);
			}
		}

		Maths::FVector3 FilletOrigin2(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Vector("origin2", Maths::FVector3(0.0f, 0.0f, 0.0f))
				: Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletOrigin2(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetVector("origin2", p_origin);
			}
		}

		Maths::FVector3 FilletDir2(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Vector("dir2", Maths::FVector3(0.0f, 0.0f, 0.0f))
				: Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetFilletDir2(Feature& p_feature, const Maths::FVector3& p_dir)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetVector("dir2", p_dir);
			}
		}


		bool ExecuteFillet(Feature& p_feature)
		{
        // Read off the row once: this runs on every recompute of the chain, and the
        // task panel even re-runs it in a loop while it shrinks the radius.
        const float radius = FilletRadius(p_feature);
        const bool useAllEdges = FilletUseAllEdges(p_feature);
        // Resolving the references of this feature reads the shape below it, and a
        // recompute of that shape is free to leave a reference pointing at an
        // element that is not there any more. Both the lookup and the fillet report
        // that by throwing - Base::Exception for the references, Standard_Failure
        // from the kernel - and an exception that leaves execute() terminates the
        // application, so every path of this function is guarded.
        Part::TopoShape baseShape;
        std::vector<Part::TopoShape> baseEdge;
        try
        {
            baseShape = p_feature.getBaseTopoShape();
            baseEdge = p_feature.getBaseTopoEdgeShapes();
        }
        catch (Base::Exception& e)
        {
            CORE_ERROR("[Fillet] {0}: {1}", p_feature.GetName(), e.what());
            return false;
        }
        catch (Standard_Failure& e)
        {
            CORE_ERROR("[Fillet] {0}: {1}", p_feature.GetName(), e.GetMessageString());
            return false;
        }
        std::vector<Part::TopoShape> edges =useAllEdges ? baseShape.getSubTopoShapes(TopAbs_EDGE) : baseEdge ;
        try
        {
            Part::TopoShape resShape(0);
            // The op code is what tags the names of the new fillet faces/edges, so
            // a later operation (or a reference) can tell where they came from.
            resShape.makeElementFillet(baseShape, edges, radius, radius, Part::OpCodes::Fillet);
            if (resShape.isNull()) {
                return false;
            }
            LogTopoElementNames(resShape, "fillet");
            TopTools_ListOfShape aLarg;
            aLarg.Append(baseShape.getShape());
            if (!BRepAlgo::IsValid(aLarg, baseShape.getShape(), Standard_False, Standard_False)) {
                ShapeFix_ShapeTolerance aSFT;
                aSFT.LimitTolerance(
                    baseShape.getShape(),
                    Precision::Confusion(),
                    Precision::Confusion(),
                    TopAbs_SHAPE
                );
            }
            // Hand the result over through setResultShape so its mapped names stay
            // with it: those names are what a feature stacked on this fillet has to
            // resolve its own references against.
            p_feature.setResultShape(resShape);

            // Determine the cut direction by comparing volumes: filleting a
            // convex edge removes material (res smaller), filleting a concave
            // edge adds material (res larger). This performs only one boolean
            // cut and avoids relying on an empty-result heuristic.
            GProp_GProps baseProps;
            GProp_GProps resProps;
            BRepGProp::VolumeProperties(baseShape.getShape(), baseProps);
            BRepGProp::VolumeProperties(resShape.getShape(), resProps);
            const double baseVol = baseProps.Mass();
            const double resVol = resProps.Mass();
            const double tol = 1e-7 * std::max(baseVol, 1.0);
            // The sliver of material that went away, or the one that was added on a
            // concave edge: this is the material of the feature, which is what a
            // pattern in its "feature" mode repeats.
            Part::TopoShape removedPart;
            Part::TopoShape addedPart;
            if (resVol < baseVol - tol) {
                removedPart = baseShape.makeElementCut(resShape);
            }
            else if (resVol > baseVol + tol) {
                addedPart = resShape.makeElementCut(baseShape);
            }
            else {
                // Volumes (nearly) equal or shape not measurable: fall back to
                // the empty-result heuristic.
                removedPart = baseShape.makeElementCut(resShape);
                if (removedPart.isNull() || removedPart.isEmpty()) {
                    removedPart = Part::TopoShape();
                    addedPart = resShape.makeElementCut(baseShape);
                }
            }
            const bool subtractive = !removedPart.isNull();
            SetFilletToolSubtractive(p_feature, subtractive);
            p_feature.toolShape = subtractive ? removedPart : addedPart;
            p_feature.getPreviewShape() = p_feature.toolShape;
            return true;
        }
        catch (Standard_Failure& e)
        {
            CORE_ERROR("[Fillet] {0}: {1}", p_feature.GetName(), e.GetMessageString());
            return false;
        }
        catch (Base::Exception& e)
        {
            CORE_ERROR("[Fillet] {0}: {1}", p_feature.GetName(), e.what());
            return false;
        }
        catch (const std::exception& e)
        {
            CORE_ERROR("[Fillet] {0}: {1}", p_feature.GetName(), e.what());
            return false;
        }
        return true;
	}

		bool FilletIsSubtractive(Feature const& p_feature)
		{
			return FilletToolSubtractive(p_feature);
		}
	}
}
