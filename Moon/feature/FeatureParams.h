#pragma once

// The small readers and writers every feature operation needs: one value out of the feature's
// data row, under the key a document stores it under, with the default the feature was created
// with (see FeatureData::SetInteger and friends).
//
// They were copied into six of the FeatureOps*.cpp files as the types were ported (stage S5 of
// docs/FeatureRebuild.md). One copy, in a header, so that a new type has them for free and a
// change to the "missing row means default" rule only has to happen once.
//
// A missing row is not an error: a feature built before the rows existed - or one being built
// right now, before its row was made - answers with its default, the same way it did when the
// defaults lived in members.

#include "core/EcsContext.h"
#include "feature/Feature.h"
#include "feature/FeatureData.h"

#include <Maths/FVector3.h>

namespace MOON
{
	namespace FeatureOps
	{
		namespace detail
		{
			inline FeatureData const* ReadRow(Feature const& p_feature)
			{
				return GetEcsContext.GetFeatureManager().Find(p_feature.GetEntity());
			}

			inline int IntOf(Feature const& p_feature, const char* p_key, int p_default)
			{
				FeatureData const* data = ReadRow(p_feature);
				return data != nullptr ? data->Integer(p_key, p_default) : p_default;
			}

			inline void SetIntOf(Feature& p_feature, const char* p_key, int p_value)
			{
				if (FeatureData* data = p_feature.Data()) {
					data->SetInteger(p_key, p_value);
				}
			}

			inline double NumberOf(Feature const& p_feature, const char* p_key, double p_default)
			{
				FeatureData const* data = ReadRow(p_feature);
				return data != nullptr ? data->Number(p_key, p_default) : p_default;
			}

			inline void SetNumberOf(Feature& p_feature, const char* p_key, double p_value)
			{
				if (FeatureData* data = p_feature.Data()) {
					data->SetNumber(p_key, p_value);
				}
			}

			inline bool FlagOf(
				Feature const& p_feature, const char* p_key, bool p_default = false)
			{
				FeatureData const* data = ReadRow(p_feature);
				return data != nullptr ? data->Flag(p_key, p_default) : p_default;
			}

			inline void SetFlagOf(Feature& p_feature, const char* p_key, bool p_value)
			{
				if (FeatureData* data = p_feature.Data()) {
					data->SetFlag(p_key, p_value);
				}
			}

			inline Maths::FVector3 VectorOf(
				Feature const& p_feature,
				const char* p_key,
				const Maths::FVector3& p_default)
			{
				FeatureData const* data = ReadRow(p_feature);
				return data != nullptr ? data->Vector(p_key, p_default) : p_default;
			}

			inline void SetVectorOf(
				Feature& p_feature, const char* p_key, const Maths::FVector3& p_value)
			{
				if (FeatureData* data = p_feature.Data()) {
					data->SetVector(p_key, p_value);
				}
			}
		}
	}
}
