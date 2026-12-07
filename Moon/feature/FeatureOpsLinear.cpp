// The linear pattern, as an operation instead of a class.
//
// Same treatment as the circular one (see FeatureOpsPolar.cpp and stage "S5 wrap-up" of
// docs/FeatureRebuild.md): the object in the chain is a plain Feature3D whose row says
// "LinearPatternFeature", and this file is what that type does. The two directions are the
// geometry row of feature/FeatureGeomData.h (double precision); the originals are RepeatData.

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
#include <gp_Dir.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>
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
			// The parameter readers and writers every operation shares (feature/FeatureParams.h).
			using namespace detail;

			DirectionData* RowForWriting(Feature& p_feature)
			{
				EcsManager<DirectionData>& manager = GetEcsContext.GetDirectionManager();
				if (!manager.HasComponent(p_feature.GetEntity())) {
					manager.Create(p_feature.GetEntity());
				}
				return manager.Find(p_feature.GetEntity());
			}

			gp_Vec DirectionOf(Feature const& p_feature, bool p_second)
			{
				if (DirectionData* row
					= GetEcsContext.GetDirectionManager().Find(p_feature.GetEntity())) {
					return p_second ? row->direction2 : row->direction;
				}
				return p_second ? gp_Vec(0.0, 1.0, 0.0) : gp_Vec(0.0, 0.0, 1.0);
			}

			void SetDirectionOf(Feature& p_feature, bool p_second, const gp_Dir& p_direction)
			{
				if (DirectionData* row = RowForWriting(p_feature)) {
					gp_Vec& slot = p_second ? row->direction2 : row->direction;
					slot = gp_Vec(p_direction);
				}
			}

			/// One of the pattern's integers, under its key and with its default.
			float FloatOf(Feature const& p_feature, const char* p_key, double p_default)
			{
				FeatureData const* data = ReadRow(p_feature);
				return static_cast<float>(
					data != nullptr ? data->Number(p_key, p_default) : p_default);
			}

			void SetFloatOf(Feature& p_feature, const char* p_key, float p_value)
			{
				if (FeatureData* data = p_feature.Data()) {
					data->SetNumber(p_key, static_cast<double>(p_value));
				}
			}
		}

		void CreateLinearPattern(Feature& p_feature)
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
				if (!has("directionType")) {
					data->SetInteger("directionType", LinearDirectionSketchX);
				}
				if (!has("dimensionMode")) {
					data->SetInteger("dimensionMode", LinearDimensionExtent);
				}
				if (!has("occurrences")) {
					data->SetInteger("occurrences", 2);
				}
				if (!has("length")) {
					data->SetNumber("length", 10.0);
				}
				if (!has("reverse")) {
					data->SetFlag("reverse", false);
				}
				if (!has("directionType2")) {
					data->SetInteger("directionType2", LinearDirectionSketchY);
				}
				if (!has("dimensionMode2")) {
					data->SetInteger("dimensionMode2", LinearDimensionExtent);
				}
				if (!has("occurrences2")) {
					data->SetInteger("occurrences2", 1);
				}
				if (!has("length2")) {
					data->SetNumber("length2", 10.0);
				}
				if (!has("reverse2")) {
					data->SetFlag("reverse2", false);
				}
			}
			// The directions start on the world axes; the panel puts them where the user wants
			// them, and the operation re-reads them from the sketch for the sketch modes.
			if (DirectionData* row = RowForWriting(p_feature)) {
				row->direction = gp_Vec(1.0, 0.0, 0.0);
				row->direction2 = gp_Vec(0.0, 1.0, 0.0);
			}
		}

		int LinearMode(Feature const& p_feature)
		{
			return IntOf(p_feature, "mode", static_cast<int>(TransformMode::Feature));
		}

		void SetLinearMode(Feature& p_feature, int p_mode)
		{
			SetIntOf(p_feature, "mode", p_mode);
		}

		int LinearDirectionType(Feature const& p_feature)
		{
			return IntOf(p_feature, "directionType", LinearDirectionSketchX);
		}

		void SetLinearDirectionType(Feature& p_feature, int p_direction_type)
		{
			SetIntOf(p_feature, "directionType", p_direction_type);
		}

		int LinearDimensionMode(Feature const& p_feature)
		{
			return IntOf(p_feature, "dimensionMode", LinearDimensionExtent);
		}

		void SetLinearDimensionMode(Feature& p_feature, int p_dimension_mode)
		{
			SetIntOf(p_feature, "dimensionMode", p_dimension_mode);
		}

		int LinearOccurrences(Feature const& p_feature)
		{
			return IntOf(p_feature, "occurrences", 2);
		}

		void SetLinearOccurrences(Feature& p_feature, int p_occurrences)
		{
			SetIntOf(p_feature, "occurrences", p_occurrences);
		}

		float LinearLength(Feature const& p_feature)
		{
			return FloatOf(p_feature, "length", 10.0);
		}

		void SetLinearLength(Feature& p_feature, float p_length)
		{
			SetFloatOf(p_feature, "length", p_length);
		}

		bool LinearReverse(Feature const& p_feature)
		{
			return FlagOf(p_feature, "reverse");
		}

		void SetLinearReverse(Feature& p_feature, bool p_reverse)
		{
			SetFlagOf(p_feature, "reverse", p_reverse);
		}

		int LinearDirectionType2(Feature const& p_feature)
		{
			return IntOf(p_feature, "directionType2", LinearDirectionSketchY);
		}

		void SetLinearDirectionType2(Feature& p_feature, int p_direction_type2)
		{
			SetIntOf(p_feature, "directionType2", p_direction_type2);
		}

		int LinearDimensionMode2(Feature const& p_feature)
		{
			return IntOf(p_feature, "dimensionMode2", LinearDimensionExtent);
		}

		void SetLinearDimensionMode2(Feature& p_feature, int p_dimension_mode2)
		{
			SetIntOf(p_feature, "dimensionMode2", p_dimension_mode2);
		}

		int LinearOccurrences2(Feature const& p_feature)
		{
			return IntOf(p_feature, "occurrences2", 1);
		}

		void SetLinearOccurrences2(Feature& p_feature, int p_occurrences2)
		{
			SetIntOf(p_feature, "occurrences2", p_occurrences2);
		}

		float LinearLength2(Feature const& p_feature)
		{
			return FloatOf(p_feature, "length2", 10.0);
		}

		void SetLinearLength2(Feature& p_feature, float p_length2)
		{
			SetFloatOf(p_feature, "length2", p_length2);
		}

		bool LinearReverse2(Feature const& p_feature)
		{
			return FlagOf(p_feature, "reverse2");
		}

		void SetLinearReverse2(Feature& p_feature, bool p_reverse2)
		{
			SetFlagOf(p_feature, "reverse2", p_reverse2);
		}

		bool LinearApplySketchDirection(Feature& p_feature, int p_direction, int p_axis)
		{
			SketcherObj* sketch = p_feature.findBaseSketch();
			if (sketch == nullptr) {
				return false;
			}

			Base::Vector3d axis;
			switch (p_axis) {
			case LinearDirectionSketchX:
				axis = sketch->getPlaneXAxis();
				break;
			case LinearDirectionSketchY:
				axis = sketch->getPlaneYAxis();
				break;
			default: {
				double normal[3] = {0.0, 0.0, 1.0};
				sketch->getPlaneNormal(normal);
				axis = Base::Vector3d(normal[0], normal[1], normal[2]);
				break;
			}
			}
			if (axis.Length() < Precision::Confusion()) {
				return false;
			}

			const gp_Dir dir(axis.x, axis.y, axis.z);
			if (p_direction == 2) {
				SetDirectionOf(p_feature, true, dir);
				SetLinearDirectionType2(p_feature, p_axis);
			}
			else {
				SetDirectionOf(p_feature, false, dir);
				SetLinearDirectionType(p_feature, p_axis);
			}
			return true;
		}

		void SetLinearDirection(
			Feature& p_feature, int p_direction, const gp_Dir& p_direction_value)
		{
			SetDirectionOf(p_feature, p_direction == 2, p_direction_value);
		}

		gp_Vec LinearDirection(Feature const& p_feature, int p_direction)
		{
			return DirectionOf(p_feature, p_direction == 2);
		}

		bool ExecuteLinearPattern(Feature& p_feature)
		{
			// Read off the row once: this runs on every recompute of the chain.
			const int mode = LinearMode(p_feature);
			const int directionType = LinearDirectionType(p_feature);
			const int directionType2 = LinearDirectionType2(p_feature);
			const int dimensionMode = LinearDimensionMode(p_feature);
			const int dimensionMode2 = LinearDimensionMode2(p_feature);
			const int occurrences = LinearOccurrences(p_feature);
			const int occurrences2 = LinearOccurrences2(p_feature);
			const float length = LinearLength(p_feature);
			const float length2 = LinearLength2(p_feature);
			const bool reverse = LinearReverse(p_feature);
			const bool reverse2 = LinearReverse2(p_feature);
			try {
				Part::TopoShape baseShape = p_feature.getBaseTopoShape();
				if (baseShape.isNull()) {
					CORE_ERROR(
						"[LinearPattern] {0}: there is no shape below it to pattern",
						p_feature.GetName());
					return false;
				}

				// The directions belong to the sketch the body was built from, so they are read
				// again here instead of being trusted from the last time the panel set them:
				// turning that sketch has to turn the pattern with it.
				if (directionType != LinearDirectionPickedEdge) {
					LinearApplySketchDirection(p_feature, 1, directionType);
				}
				if (directionType2 != LinearDirectionPickedEdge) {
					LinearApplySketchDirection(p_feature, 2, directionType2);
				}

				const int count1 = std::max(occurrences, 1);
				const int count2 = std::max(occurrences2, 1);

				// One step per direction, following FreeCAD: an extent is shared by the
				// instances that sit between its ends, a spacing is the step itself.
				gp_Vec step1(0.0, 0.0, 0.0);
				if (count1 > 1) {
					const double extent = static_cast<double>(length);
					if (std::fabs(extent) < Precision::Confusion()) {
						CORE_ERROR(
							"[LinearPattern] {0}: the pattern length is null",
							p_feature.GetName());
						return false;
					}
					const double distance = dimensionMode == LinearDimensionSpacing
						? extent
						: extent / (count1 - 1);
					gp_Dir axis(DirectionOf(p_feature, false));
					if (reverse) {
						axis.Reverse();
					}
					step1 = gp_Vec(axis) * distance;
				}

				gp_Vec step2(0.0, 0.0, 0.0);
				if (count2 > 1) {
					const double extent = static_cast<double>(length2);
					if (std::fabs(extent) < Precision::Confusion()) {
						CORE_ERROR(
							"[LinearPattern] {0}: the second pattern length is null",
							p_feature.GetName());
						return false;
					}
					const double distance = dimensionMode2 == LinearDimensionSpacing
						? extent
						: extent / (count2 - 1);
					gp_Dir axis(DirectionOf(p_feature, true));
					if (reverse2) {
						axis.Reverse();
					}
					step2 = gp_Vec(axis) * distance;
				}

				ZoneScopedN("LinearPattern");
				// Every combination of the two directions. The identity comes first: it is the
				// original, which the base holds already and which every mode keeps.
				std::vector<gp_Trsf> transformations;
				transformations.reserve(
					static_cast<size_t>(count1) * static_cast<size_t>(count2));
				transformations.push_back(gp_Trsf());
				for (int i = 0; i < count1; ++i) {
					for (int j = 0; j < count2; ++j) {
						if (i == 0 && j == 0) {
							continue;
						}
						gp_Trsf translation;
						translation.SetTranslation(step1 * i + step2 * j);
						transformations.push_back(translation);
					}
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
					// The preview shows the copies the pattern adds, not the finished body they
					// are fused with: that one is already on screen.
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
						"[LinearPattern] {0}: fusing the instances produced no shape",
						p_feature.GetName());
					return false;
				}

				p_feature.getPreviewShape() = preview.isNull() ? result : preview;
				p_feature.setResultShape(result);
				CORE_INFO(
					"[LinearPattern] {0}: {1} by {2} instance(s)",
					p_feature.GetName(), count1, count2);
				return true;
			}
			catch (const Standard_Failure& e) {
				CORE_ERROR(
					"[LinearPattern] {0}: {1}", p_feature.GetName(), e.GetMessageString());
			}
			catch (const Base::Exception& e) {
				CORE_ERROR("[LinearPattern] {0}: {1}", p_feature.GetName(), e.what());
			}
			catch (const std::exception& e) {
				CORE_ERROR("[LinearPattern] {0}: {1}", p_feature.GetName(), e.what());
			}
			catch (...) {
				CORE_ERROR("[LinearPattern] {0}: unknown error", p_feature.GetName());
			}
			return false;
		}
	}
}
