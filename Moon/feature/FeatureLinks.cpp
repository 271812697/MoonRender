#include "feature/FeatureLinks.h"

#include "core/EcsContext.h"
#include "feature/Feature.h"
#include "feature/FeatureBaseProfile.h"
#include "feature/FeatureManager.h"
#include "feature/LinearPatternFeature.h"
#include "feature/LoftFeature.h"
#include "feature/MirrorFeature.h"
#include "feature/PipeFeature.h"
#include "feature/PolarPatternFeature.h"
#include "feature/SketcherFeature.h"

namespace MOON
{
	void MirrorLinks(Feature& p_feature)
	{
		// The links live on the classes themselves now; nothing needs mirroring.
		(void)p_feature;
	}

	Feature* ResolveLinkIn(Feature& p_owner, ::Ecs::Entity p_entity)
	{
		(void)p_owner;
		if (p_entity.isNull())
		{
			return nullptr;
		}
		return GetEcsContext.GetFeatureManager().Find(p_entity);
	}

	std::vector<Feature*> GetSections(Feature& p_loft)
	{
		if (auto* loft = dynamic_cast<LoftFeature*>(&p_loft))
		{
			return loft->sections;
		}
		return {};
	}

	void SetSections(Feature& p_loft, const std::vector<Feature*>& p_sections)
	{
		if (auto* loft = dynamic_cast<LoftFeature*>(&p_loft))
		{
			loft->sections = p_sections;
		}
	}

	std::vector<Feature*> GetOriginals(Feature& p_feature)
	{
		if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature))
		{
			return mirror->originals;
		}
		if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature))
		{
			return polar->originals;
		}
		if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature))
		{
			return linear->originals;
		}
		return {};
	}

	void SetOriginals(Feature& p_feature, const std::vector<Feature*>& p_originals)
	{
		if (auto* mirror = dynamic_cast<MirrorFeature*>(&p_feature))
		{
			mirror->originals = p_originals;
			return;
		}
		if (auto* polar = dynamic_cast<PolarPatternFeature*>(&p_feature))
		{
			polar->originals = p_originals;
			return;
		}
		if (auto* linear = dynamic_cast<LinearPatternFeature*>(&p_feature))
		{
			linear->originals = p_originals;
		}
	}

	Feature* GetProfile(Feature& p_feature)
	{
		if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature))
		{
			return profile->getProfile();
		}
		if (auto* pipe = dynamic_cast<PipeFeature*>(&p_feature))
		{
			return pipe->getProfile();
		}
		return nullptr;
	}

	void SetProfile(Feature& p_feature, Feature* p_profile)
	{
		SketcherFeature* sketch = dynamic_cast<SketcherFeature*>(p_profile);
		if (auto* profile = dynamic_cast<FeatureBaseProfile*>(&p_feature))
		{
			profile->setProfile(sketch);
		}
	}
}
