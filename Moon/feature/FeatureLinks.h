#pragma once

#include <Ecs/Entity.h>

#include "feature/FeatureRef.h"

#include <vector>

namespace MOON
{
	class Feature;

	/** Kept for call sites that used to synchronise the old capability rows.
	 *
	 * With the inherited feature classes back, a link is a member of the class that owns it
	 * (a pattern's originals, a loft's sections, a profile's sketch, a pipe's spine), so there
	 * is no second copy to keep in step. The function remains as a no-op for source
	 * compatibility. */
	void MirrorLinks(FeatureRef p_feature);

	/** The sections of a loft - the profile is not one of them; it is the profile link. */
	std::vector<FeatureRef> GetSections(FeatureRef p_loft);
	void SetSections(FeatureRef p_loft, const std::vector<FeatureRef>& p_sections);

	/** The instances a transform feature repeats: a mirror's, a circular pattern's or a
	 * linear one's. */
	std::vector<FeatureRef> GetOriginals(FeatureRef p_feature);
	void SetOriginals(FeatureRef p_feature, const std::vector<FeatureRef>& p_originals);

	/** The profile link of a profile-based feature. */
	FeatureRef GetProfile(FeatureRef p_feature);
	void SetProfile(FeatureRef p_feature, FeatureRef p_profile);
}
