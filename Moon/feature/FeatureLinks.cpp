#include "feature/FeatureLinks.h"

#include "core/EcsContext.h"
#include "core/geometry/GeometryService.h"
#include "feature/Feature.h"
#include "feature/FeatureParameters.h"
#include "feature/FeatureManager.h"

namespace MOON
{
	namespace
	{
		std::vector<Geometry::FeatureHandle> HandlesOf(
			const std::vector<FeatureRef>& p_features)
		{
			std::vector<Geometry::FeatureHandle> handles;
			handles.reserve(p_features.size());
			for (FeatureRef feature : p_features)
			{
				handles.push_back(feature.GetGeometryHandle());
			}
			return handles;
		}

		std::vector<FeatureRef> RefsOf(
			const std::vector<Geometry::FeatureHandle>& p_handles)
		{
			std::vector<FeatureRef> features;
			features.reserve(p_handles.size());
			for (Geometry::FeatureHandle handle : p_handles)
			{
				features.push_back(handle ? FeatureRef(handle) : FeatureRef{});
			}
			return features;
		}
	}

	void MirrorLinks(FeatureRef p_feature)
	{
		// The links live on the classes themselves now; nothing needs mirroring.
		(void)p_feature;
	}

	std::vector<FeatureRef> GetSections(FeatureRef p_loft)
	{
		GeometryService& geometry = GeometryService::Get();
		return RefsOf(geometry.TakeResult(geometry.GetFeatureLinks(
			p_loft.GetGeometryHandle(),
			static_cast<uint32_t>(
				FeatureParameters::FeaturePropertyId::Sections))).features);
	}

	void SetSections(FeatureRef p_loft, const std::vector<FeatureRef>& p_sections)
	{
		GeometryService& geometry = GeometryService::Get();
		geometry.ReleaseResult(geometry.SetFeatureLinks(
			p_loft.GetGeometryHandle(),
			static_cast<uint32_t>(
				FeatureParameters::FeaturePropertyId::Sections),
			HandlesOf(p_sections)));
	}

	std::vector<FeatureRef> GetOriginals(FeatureRef p_feature)
	{
		GeometryService& geometry = GeometryService::Get();
		return RefsOf(geometry.TakeResult(geometry.GetFeatureLinks(
			p_feature.GetGeometryHandle(),
			static_cast<uint32_t>(
				FeatureParameters::FeaturePropertyId::Originals))).features);
	}

	void SetOriginals(FeatureRef p_feature, const std::vector<FeatureRef>& p_originals)
	{
		GeometryService& geometry = GeometryService::Get();
		geometry.ReleaseResult(geometry.SetFeatureLinks(
			p_feature.GetGeometryHandle(),
			static_cast<uint32_t>(
				FeatureParameters::FeaturePropertyId::Originals),
			HandlesOf(p_originals)));
	}

	FeatureRef GetProfile(FeatureRef p_feature)
	{
		GeometryService& geometry = GeometryService::Get();
		return FeatureRef(geometry.TakeResult(geometry.GetFeatureLink(
			p_feature.GetGeometryHandle(),
			static_cast<uint32_t>(
				FeatureParameters::FeaturePropertyId::Profile))).feature);
	}

	void SetProfile(FeatureRef p_feature, FeatureRef p_profile)
	{
		GeometryService& geometry = GeometryService::Get();
		geometry.ReleaseResult(geometry.SetFeatureLink(
			p_feature.GetGeometryHandle(),
			static_cast<uint32_t>(
				FeatureParameters::FeaturePropertyId::Profile),
			p_profile.GetGeometryHandle()));
	}
}
