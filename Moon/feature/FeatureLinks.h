#pragma once

#include <Ecs/Entity.h>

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
	void MirrorLinks(Feature& p_feature);

	/** The feature an entity names, resolved through the FeatureManager. */
	Feature* ResolveLinkIn(Feature& p_owner, ::Ecs::Entity p_entity);

	/** The sections of a loft - the profile is not one of them; it is the profile link. */
	std::vector<Feature*> GetSections(Feature& p_loft);
	void SetSections(Feature& p_loft, const std::vector<Feature*>& p_sections);

	/** The instances a transform feature repeats: a mirror's, a circular pattern's or a
	 * linear one's. */
	std::vector<Feature*> GetOriginals(Feature& p_feature);
	void SetOriginals(Feature& p_feature, const std::vector<Feature*>& p_originals);

	/** The profile link of a profile-based feature. */
	Feature* GetProfile(Feature& p_feature);
	void SetProfile(Feature& p_feature, Feature* p_profile);
}
