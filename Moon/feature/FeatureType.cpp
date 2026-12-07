#include "feature/FeatureType.h"

#include "core/EcsContext.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"

namespace MOON
{
	const char* FeatureTypeOf(Feature const* p_feature)
	{
		if (p_feature == nullptr) {
			return nullptr;
		}
		// The type is data now (FeatureData::type): a feature whose class is gone - it is only
		// its row - says which type it is from there. The classes below are the ones that
		// still have an implementation of their own; stage S5 is moving them one at a time.
		if (FeatureData const* data
			= GetEcsContext.GetFeatureManager().Find(p_feature->GetEntity())) {
			if (!data->type.empty()) {
				return data->type.c_str();
			}
		}

		// A shape on its own - an imported one, or a primitive - is what is left when nothing
		// more specific matched: every feature that produces a solid derives from this, so the
		// check has to come after all of them. What a document writes for one is where its
		// shape came from (see MoonDocument::writeFeature): without a type of its own an
		// imported shape was left out of the file, and every feature built on it - a pad on
		// one of its faces - came back pointing at the wrong place in the chain.
		if (dynamic_cast<const Feature3D*>(p_feature) != nullptr) {
			return "Feature3D";
		}
		return nullptr;
	}
}
