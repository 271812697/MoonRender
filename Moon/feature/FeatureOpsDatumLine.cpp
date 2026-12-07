// The datum line, as an operation instead of a class.
//
// Same treatment as the thickness (see FeatureOpsThickness.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature3D whose row says
// "DatumLineFeature", and this file is what that type does.

#include "TopoShape.h"

#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureOps.h"

#include <BRepBuilderAPI_MakeEdge.hxx>
#include <Precision.hxx>
#include <TopoDS_Edge.hxx>
#include <gp_Pnt.hxx>

#include <cmath>

namespace MOON
{
	namespace FeatureOps
	{
		void CreateDatumLine(Feature& p_feature)
		{
			// The defaults are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A
			// key that is already there is left alone (a document being read fills the row in
			// right after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				if (data->parameters.find("origin") == data->parameters.end()) {
					data->SetVector("origin", Maths::FVector3(0.0f, 0.0f, 0.0f));
				}
				if (data->parameters.find("direction") == data->parameters.end()) {
					data->SetVector("direction", Maths::FVector3(0.0f, 0.0f, 1.0f));
				}
				if (data->parameters.find("length") == data->parameters.end()) {
					data->SetNumber("length", 10.0);
				}
			}
		}

		bool ExecuteDatumLine(Feature& p_feature)
		{
			// Read off the row once: this runs on every recompute of the chain.
			FeatureData const* data = p_feature.Data();
			const Maths::FVector3 origin
				= data != nullptr ? data->Vector("origin", Maths::FVector3(0.0f, 0.0f, 0.0f))
					: Maths::FVector3(0.0f, 0.0f, 0.0f);
			Maths::FVector3 dir
				= data != nullptr
					? data->Vector("direction", Maths::FVector3(0.0f, 0.0f, 1.0f))
					: Maths::FVector3(0.0f, 0.0f, 1.0f);
			const float length = static_cast<float>(
				data != nullptr ? data->Number("length", 10.0) : 10.0);
		try {
			const double dirLen = std::sqrt(
				static_cast<double>(dir.x) * dir.x
				+ static_cast<double>(dir.y) * dir.y
				+ static_cast<double>(dir.z) * dir.z
			);
			if (dirLen < Precision::Confusion()) {
				dir = Maths::FVector3(0.0f, 0.0f, 1.0f);
			}
			else {
				const double inv = 1.0 / dirLen;
				dir.x = static_cast<float>(dir.x * inv);
				dir.y = static_cast<float>(dir.y * inv);
				dir.z = static_cast<float>(dir.z * inv);
			}

			// The placement is the center of the finite display segment.
			const double halfLen = static_cast<double>(length) * 0.5;
			gp_Pnt p0(
				origin.x - dir.x * halfLen,
				origin.y - dir.y * halfLen,
				origin.z - dir.z * halfLen
			);
			gp_Pnt p1(
				origin.x + dir.x * halfLen,
				origin.y + dir.y * halfLen,
				origin.z + dir.z * halfLen
			);

			BRepBuilderAPI_MakeEdge mkEdge(p0, p1);
			if (!mkEdge.IsDone()) {
				return false;
			}

			const TopoDS_Shape edge = mkEdge.Edge();
			// Unlike the other features this one hands on a bare shape, so it carries
			// no mapped names: a datum has nothing it was derived from and nothing
			// above it references by name yet. Going through setResultShape() would
			// only warn about that on every recompute.
			FeatureShape(p_feature).setShape(edge);
			p_feature.getPreviewShape().setShape(edge);
			return true;
		}
		catch (const Standard_Failure& e) {
			CORE_ERROR("DatumLine execute failed: {}", e.GetMessageString());
			return false;
		}
		}
	}
}
