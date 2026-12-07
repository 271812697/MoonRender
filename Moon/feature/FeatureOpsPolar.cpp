// The circular pattern, as an operation instead of a class.
//
// Same treatment as the mirror (see FeatureOpsMirror.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature3D whose row says
// "PolarPatternFeature", and this file is what that type does. The axis is the geometry row of
// feature/FeatureGeomData.h (double precision); the originals are the RepeatData link row.

#include "TopoShape.h"

#include "core/EcsContext.h"
#include "core/log.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"
#include "feature/FeatureLinks.h"
#include "feature/FeatureOps.h"
#include "feature/FeatureParams.h"
#include "feature/TransformHelper.h"
#include "feature/TransformMode.h"

#include "ElementNamingUtils.h"
#include "Sketcher/SketcherObj.h"

#include <Precision.hxx>
#include <gp_Ax1.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <tracy/Tracy.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

namespace MOON
{
	namespace FeatureOps
	{
		namespace
		{
			constexpr double kPi = 3.14159265358979323846;

			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;

			void WriteAxis(Feature& p_feature, const gp_Ax1& p_axis)
			{
				EcsManager<AxisData>& manager = GetEcsContext.GetAxisManager();
				if (!manager.HasComponent(p_feature.GetEntity())) {
					manager.Create(p_feature.GetEntity());
				}
				if (AxisData* row = manager.Find(p_feature.GetEntity())) {
					row->axis = p_axis;
				}
			}
		}

		void CreatePolarPattern(Feature& p_feature)
		{
			// The defaults are written into the row rather than kept in members, so what the
			// feature builds with and what a document writes for it are the same numbers. A
			// key that is already there is left alone (a document being read fills the row in
			// right after the feature was created).
			if (FeatureData* data = p_feature.Data()) {
				const auto has = [data](const char* p_key) {
					return data->parameters.find(p_key) != data->parameters.end();
				};
				if (!has("mode")) {
					// The "feature" mode is what FreeCAD defaults to as well: only the material
					// of the picked features is repeated, onto the same base.
					data->SetInteger("mode", static_cast<int>(TransformMode::Feature));
				}
				if (!has("axisType")) {
					data->SetInteger("axisType", PolarAxisSketchNormal);
				}
				if (!has("occurrences")) {
					data->SetInteger("occurrences", 4);
				}
				if (!has("angle")) {
					data->SetNumber("angle", 360.0);
				}
				if (!has("reverse")) {
					data->SetFlag("reverse", false);
				}
			}
			// The axis starts as the Z axis of the world; the panel puts it where the user
			// wants it, and the operation re-reads it from the sketch for the sketch modes.
			WriteAxis(p_feature, gp_Ax1(gp_Pnt(0.0, 0.0, 0.0), gp_Dir(0.0, 0.0, 1.0)));
		}

		int PolarMode(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Integer("mode", static_cast<int>(TransformMode::Feature))
				: static_cast<int>(TransformMode::Feature);
		}

		void SetPolarMode(Feature& p_feature, int p_mode)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("mode", p_mode);
			}
		}

		int PolarAxisType(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr
				? data->Integer("axisType", PolarAxisSketchNormal)
				: PolarAxisSketchNormal;
		}

		void SetPolarAxisType(Feature& p_feature, int p_axis_type)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("axisType", p_axis_type);
			}
		}

		int PolarOccurrences(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr ? data->Integer("occurrences", 4) : 4;
		}

		void SetPolarOccurrences(Feature& p_feature, int p_occurrences)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetInteger("occurrences", p_occurrences);
			}
		}

		float PolarAngle(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return static_cast<float>(data != nullptr ? data->Number("angle", 360.0) : 360.0);
		}

		void SetPolarAngle(Feature& p_feature, float p_angle)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetNumber("angle", static_cast<double>(p_angle));
			}
		}

		bool PolarReverse(Feature const& p_feature)
		{
			FeatureData const* data = ReadRow(p_feature);
			return data != nullptr && data->Flag("reverse", false);
		}

		void SetPolarReverse(Feature& p_feature, bool p_reverse)
		{
			if (FeatureData* data = p_feature.Data()) {
				data->SetFlag("reverse", p_reverse);
			}
		}

		bool PolarApplySketchAxis(Feature& p_feature, int p_axis)
		{
			SketcherObj* sketch = p_feature.findBaseSketch();
			if (sketch == nullptr) {
				return false;
			}

			const Base::Vector3d origin = sketch->getPlaneOrigin();
			Base::Vector3d direction;
			switch (p_axis) {
			case PolarAxisSketchX:
				direction = sketch->getPlaneXAxis();
				break;
			case PolarAxisSketchY:
				direction = sketch->getPlaneYAxis();
				break;
			default: {
				double normal[3] = {0.0, 0.0, 1.0};
				sketch->getPlaneNormal(normal);
				direction = Base::Vector3d(normal[0], normal[1], normal[2]);
				break;
			}
			}
			if (direction.Length() < Precision::Confusion()) {
				return false;
			}

			WriteAxis(p_feature, gp_Ax1(
				gp_Pnt(origin.x, origin.y, origin.z),
				gp_Dir(direction.x, direction.y, direction.z)));
			SetPolarAxisType(p_feature, p_axis);
			return true;
		}

		bool ExecutePolarPattern(Feature& p_feature)
		{
			// Read off the row once: this runs on every recompute of the chain.
			const int mode = PolarMode(p_feature);
			const int axisType = PolarAxisType(p_feature);
			const int occurrences = PolarOccurrences(p_feature);
			const float angle = PolarAngle(p_feature);
			const bool reverse = PolarReverse(p_feature);
			try {
				Part::TopoShape baseShape = p_feature.getBaseTopoShape();
				if (baseShape.isNull()) {
					CORE_ERROR(
						"[PolarPattern] {0}: there is no shape below it to pattern",
						p_feature.GetName());
					return false;
				}

				// The axis belongs to the sketch the body was built from, so it is read again
				// here instead of being trusted from the last time the panel set it: moving
				// that sketch has to move the pivot with it.
				if (axisType != PolarAxisPickedEdge) {
					PolarApplySketchAxis(p_feature, axisType);
				}

				gp_Ax1 rotationAxis = PolarAxis(p_feature);
				if (reverse) {
					rotationAxis.Reverse();
				}

				const int count = std::max(occurrences, 1);
				double step = 0.0;
				if (count > 1) {
					const double extent = std::fabs(static_cast<double>(angle));
					if (extent < 1.0e-6) {
						CORE_ERROR(
							"[PolarPattern] {0}: the pattern angle is null",
							p_feature.GetName());
						return false;
					}
					// A full turn is shared by the instances (three of them sit 120 degrees
					// apart), a smaller extent runs from the first to the last.
					const double gap = extent >= 360.0 - 1.0e-6
						? extent / count
						: extent / (count - 1);
					step = gap * kPi / 180.0;
					if (step < Precision::Angular()) {
						CORE_ERROR(
							"[PolarPattern] {0}: the pattern angle is too small for {1} "
							"occurrences",
							p_feature.GetName(), count);
						return false;
					}
				}

				ZoneScopedN("PolarPattern");
				// The identity comes first: it is the original, which the base already holds
				// and which every mode keeps.
				std::vector<gp_Trsf> transformations;
				transformations.reserve(count);
				transformations.push_back(gp_Trsf());
				for (int i = 1; i < count; ++i) {
					gp_Trsf rotation;
					rotation.SetRotation(rotationAxis, step * i);
					transformations.push_back(rotation);
				}

				Part::TopoShape result;
				Part::TopoShape preview;
				if (mode == static_cast<int>(TransformMode::Feature)) {
					result = BuildFeatureModeResult(
						p_feature, GetOriginals(p_feature), transformations, preview);
				}
				else if (transformations.size() == 1) {
					result = baseShape;
				}
				else {
					std::vector<Part::TopoShape> instances;
					instances.reserve(transformations.size());
					instances.push_back(baseShape);
					for (size_t i = 1; i < transformations.size(); ++i) {
						// The index keeps the elements of the copies apart: without it every
						// copy would name its edges exactly like the original.
						instances.push_back(baseShape.makeElementTransform(
							transformations[i],
							Data::indexSuffix(static_cast<int>(i) + 1).c_str()));
					}
					// The preview shows the shapes the pattern adds, not the finished body
					// they are fused with: the body itself is already on screen.
					std::vector<Part::TopoShape> copies(
						instances.begin() + 1, instances.end());
					preview.makeElementCompound(
						copies,
						nullptr,
						Part::TopoShape::SingleShapeCompoundCreationPolicy::returnShape);
					result.makeElementFuse(instances);
				}
				if (result.isNull()) {
					CORE_ERROR(
						"[PolarPattern] {0}: fusing the instances produced no shape",
						p_feature.GetName());
					return false;
				}

				p_feature.getPreviewShape() = preview.isNull() ? result : preview;
				p_feature.setResultShape(result);
				return true;
			}
			catch (const Standard_Failure& e) {
				CORE_ERROR(
					"[PolarPattern] {0}: {1}", p_feature.GetName(), e.GetMessageString());
			}
			catch (const Base::Exception& e) {
				CORE_ERROR("[PolarPattern] {0}: {1}", p_feature.GetName(), e.what());
			}
			catch (const std::exception& e) {
				CORE_ERROR("[PolarPattern] {0}: {1}", p_feature.GetName(), e.what());
			}
			catch (...) {
				CORE_ERROR("[PolarPattern] {0}: unknown error", p_feature.GetName());
			}
			return false;
		}
	}
}
