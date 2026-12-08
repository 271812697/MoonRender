// The revolve, as an operation instead of a class.
//
// Same treatment as the thickness and the loft (see FeatureOpsThickness.cpp and stage
// "S5 wrap-up" of docs/FeatureRebuild.md): the object in the chain is a plain Feature whose
// row says "RevolveFeature", and this file is what that type does. The five scalars are read
// and written through the functions below (the panel and the document use them too); the axis
// is the geometry row of feature/FeatureGeomData.h, at double precision.

#include "TopoShape.h"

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
#include <BRepLProp_SLProps.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <GeomAbs_Shape.hxx>
#include <Precision.hxx>
#include <ShapeAnalysis_Surface.hxx>
#include <ShapeFix_ShapeTolerance.hxx>
#include <TopoDS.hxx>
#include <gp_Dir.hxx>
#include <gp_Pln.hxx>
#include <gp_Vec.hxx>
#include <tracy/Tracy.hpp>

#include <cmath>
#include <exception>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;
		}

		void CreateRevolve(Feature& p_feature, int p_addSubType)
		{
			// The parameters are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers.
			if (FeatureData* data = p_feature.Data()) {
				// This one is an argument of the constructor, not a default: a groove is told
				// apart from a revolve here, so it is always written.
				data->SetInteger("addSubType", p_addSubType);
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has("angle")) {
					data->SetNumber("angle", 90.0);
				}
				if (!has("axisType")) {
					data->SetInteger("axisType", 0);
				}
				if (!has("reverse")) {
					data->SetFlag("reverse", false);
				}
				// The handle's position used to be an uninitialized array that only the task
				// panel ever wrote; it is a point on the model, so it starts at the origin.
				if (!has("origin")) {
					data->SetVector("origin", Maths::FVector3(0.0f, 0.0f, 0.0f));
				}
			}
		}

		float RevolveAngle(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("angle", 90.0) : 90.0);
		}

		void SetRevolveAngle(Feature& p_feature, float p_angle)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("angle", static_cast<double>(p_angle));
			}
		}

		int RevolveAddSubType(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr ? data->Integer("addSubType", 0) : 0;
		}

		void SetRevolveAddSubType(Feature& p_feature, int p_add_sub_type)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("addSubType", p_add_sub_type);
			}
		}

		int RevolveAxisType(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr ? data->Integer("axisType", 0) : 0;
		}

		void SetRevolveAxisType(Feature& p_feature, int p_axis_type)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("axisType", p_axis_type);
			}
		}

		bool RevolveReverse(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr && data->Flag("reverse", false);
		}

		void SetRevolveReverse(Feature& p_feature, bool p_reverse)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("reverse", p_reverse);
			}
		}

		Maths::FVector3 RevolveOrigin(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Vector("origin", Maths::FVector3(0.0f, 0.0f, 0.0f))
				: Maths::FVector3(0.0f, 0.0f, 0.0f);
		}

		void SetRevolveOrigin(Feature& p_feature, const Maths::FVector3& p_origin)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetVector("origin", p_origin);
			}
		}

		bool RevolveIsSubtractive(Feature const& p_feature)
		{
			return RevolveAddSubType(p_feature) == 1;
		}

		bool ExecuteRevolve(Feature& p_feature)
		{
        // Read off the row once: this runs on every recompute of the chain.
        const int addSubType = RevolveAddSubType(p_feature);
        const bool reverse = RevolveReverse(p_feature);
        const float angle = RevolveAngle(p_feature);
        try {
            Part::TopoShape face = ProfileFace(p_feature);
            // The body this revolve grows out of, or the groove cuts into: the base itself, or
            // the first solid below it when the base is the profile sketch (see
            // BaseSolidShape).
            Part::TopoShape baseShape = BaseSolidShape(p_feature);
            gp_Ax1 raxis = RevolveAxis(p_feature);
            if (reverse) {
                raxis.Reverse();
            }
            constexpr double kPi = 3.14159265358979323846;
            constexpr double kTwoPi = 2.0 * kPi;
            // Use double for the sweep angle: the old float conversion made a
            // full 360 degree turn slightly larger than 2*pi, which made the
            // start/end seam self-intersect and OCC returned only overlapping
            // faces.
            double radAngle = static_cast<double>(angle) * kPi / 180.0;
            if (std::fabs(std::fabs(radAngle) - kTwoPi) < 1.0e-9) {
                radAngle = radAngle > 0.0 ? kTwoPi : -kTwoPi;
            }
            Part::TopoShape revolve;
            {
                ZoneScopedN("Revolve");
                revolve = face.makeElementRevolve(raxis, radAngle, "Part::FaceMakerBullseye");
                p_feature.getPreviewShape() = revolve;
            }
            // The swept solid is what this feature adds (revolve) or takes away
            // (groove), whatever it is fused with or cut from below.
            p_feature.toolShape = revolve;

            Part::TopoShape resShape;
            if (!baseShape.isNull()) {
                ZoneScopedN("makeBoolen");
                if (addSubType == 0) {
                    resShape = baseShape.makeElementFuse(revolve);
                }
                else if (addSubType == 1) {
                    resShape = baseShape.makeElementCut(revolve);
                }
            }
            else {
                resShape = revolve;
            }

            // A boolean that comes back with nothing in it has failed - the swept solid,
            // the shape below it, or the way they meet (a profile that crosses the axis
            // swept most of a turn meets itself). Handing that result on commits an empty
            // feature: the panel's preview shows the tool and looks right, and the model
            // disappears. Saying so, and leaving the shape this feature had, is what
            // keeps the document whole.
            if (!baseShape.isNull()
                && resShape.getSubTopoShapes(TopAbs_FACE).empty()) {
                CORE_ERROR(
                    "{0}: the revolve and the shape below it do not make a solid "
                    "together - sweeping {1} degrees leaves nothing behind",
                    p_feature.GetName(),
                    angle);
                return false;
            }

            p_feature.setResultShape(resShape);
            return true;
        }
        catch (const Standard_Failure& e) {
            CORE_ERROR("Revolve failed: {}", e.GetMessageString());
        }
        catch (const Base::Exception& e) {
            CORE_ERROR("Revolve failed: {}", e.what());
        }
        catch (const std::exception& e) {
            CORE_ERROR("Revolve failed: {}", e.what());
        }
        catch (...) {
            CORE_ERROR("Revolve failed: unknown error");
        }
        return false;
	}
	}
}
