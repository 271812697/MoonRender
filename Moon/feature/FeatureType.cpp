#include "feature/FeatureType.h"

#include "feature/ChamferFeature.h"
#include "feature/DatumLineFeature.h"
#include "feature/DatumPlaneFeature.h"
#include "feature/ExtrudeFeature.h"
#include "feature/FilletFeature.h"
#include "feature/HelixFeature.h"
#include "feature/LinearPatternFeature.h"
#include "feature/LoftFeature.h"
#include "feature/MirrorFeature.h"
#include "feature/PipeFeature.h"
#include "feature/PolarPatternFeature.h"
#include "feature/RevolveFeature.h"
#include "feature/SketcherFeature.h"
#include "feature/ThicknessFeature.h"

namespace MOON
{
	const char* FeatureTypeOf(Feature const* p_feature)
	{
		if (p_feature == nullptr)
		{
			return nullptr;
		}
		if (dynamic_cast<SketcherFeature const*>(p_feature) != nullptr) {
			return "SketcherFeature";
		}
		if (dynamic_cast<ExtrudeFeature const*>(p_feature) != nullptr) {
			return "ExtrudeFeature";
		}
		if (dynamic_cast<RevolveFeature const*>(p_feature) != nullptr) {
			return "RevolveFeature";
		}
		if (dynamic_cast<FilletFeature const*>(p_feature) != nullptr) {
			return "FilletFeature";
		}
		if (dynamic_cast<ChamferFeature const*>(p_feature) != nullptr) {
			return "ChamferFeature";
		}
		if (dynamic_cast<ThicknessFeature const*>(p_feature) != nullptr) {
			return "ThicknessFeature";
		}
		if (dynamic_cast<DatumLineFeature const*>(p_feature) != nullptr) {
			return "DatumLineFeature";
		}
		if (dynamic_cast<DatumPlaneFeature const*>(p_feature) != nullptr) {
			return "DatumPlaneFeature";
		}
		if (dynamic_cast<PipeFeature const*>(p_feature) != nullptr) {
			return "PipeFeature";
		}
		if (dynamic_cast<PolarPatternFeature const*>(p_feature) != nullptr) {
			return "PolarPatternFeature";
		}
		if (dynamic_cast<LinearPatternFeature const*>(p_feature) != nullptr) {
			return "LinearPatternFeature";
		}
		if (dynamic_cast<MirrorFeature const*>(p_feature) != nullptr) {
			return "MirrorFeature";
		}
		if (dynamic_cast<LoftFeature const*>(p_feature) != nullptr) {
			return "LoftFeature";
		}
		if (dynamic_cast<HelixFeature const*>(p_feature) != nullptr) {
			return "HelixFeature";
		}
		if (dynamic_cast<Feature3D const*>(p_feature) != nullptr) {
			return "Feature3D";
		}
		return nullptr;
	}
}
