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
		// more specific matched: without a type of its own an imported shape was left out of
		// the document, and every feature built on it - a pad on one of its faces - came back
		// pointing at the wrong place in the chain. (There is one class for every feature now;
		// what makes this one a "Feature3D" is that its row carries no more specific type.)
		return "Feature3D";
	}
}
