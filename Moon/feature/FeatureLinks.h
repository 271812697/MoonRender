#pragma once

#include <Ecs/Entity.h>

#include <vector>

namespace MOON
{
	class Feature;

	/** Writes the capability links of one feature into their rows (feature/FeatureLinkData.h).
	 *
	 * The links are the ones only some features have: a pattern's originals, a loft's
	 * sections, a helix's axis line, a pad's up-to-face reference - plus the profile every
	 * profile feature has and the spine a pipe has, which live on FeatureData itself. This is
	 * the same arrangement Feature::MirrorToFeatureData() keeps for the links every feature
	 * has: the members are still the source of truth, and the rows are kept in step so the
	 * flip is a change of direction, not of shape (stage "S5 wrap-up" of docs/FeatureRebuild.md).
	 *
	 * Call it wherever one of those links changes, and once at the end of a feature's
	 * constructor. It does nothing for a feature that has none of them.
	 *
	 * A row is only created for a feature that actually has the capability; an empty list
	 * clears the row it already has and leaves the rest alone.
	 */
	void MirrorLinks(Feature& p_feature);

	/** The feature an entity of a link row names, or null when it is gone.
	 *
	 * The scene first, then the body the owner belongs to: a task panel rolls a feature out
	 * of the scene while it is open (ShapeHelper::rollBackToBase), and a link that named it
	 * has to keep resolving - otherwise the chain would appear to lose an entry under the
	 * user's hands.
	 */
	Feature* ResolveLinkIn(Feature& p_owner, ::Ecs::Entity p_entity);

	/** The sections of a loft (SectionsData) - the profile is not one of them; it is
	 * FeatureData::profile, the same link every profile-based feature has. */
	std::vector<Feature*> GetSections(Feature& p_loft);
	void SetSections(Feature& p_loft, const std::vector<Feature*>& p_sections);

	/** The instances a transform feature repeats (RepeatData): a mirror's, a circular
	 * pattern's or a linear one's. The same row for all three - a feature is only one of
	 * them. */
	std::vector<Feature*> GetOriginals(Feature& p_feature);
	void SetOriginals(Feature& p_feature, const std::vector<Feature*>& p_originals);

	/** The profile link (FeatureData::profile), for the types whose class is gone and which
	 * therefore have no getProfile()/setProfile() of their own any more.
	 *
	 * A Feature*, not a SketcherFeature*: the profile is whatever feature the link names, and
	 * the sketch object itself is read with FeatureOps::SketcherObjectOf. That is what lets the
	 * sketch stop being a class of its own (stage S5 of docs/FeatureRebuild.md). */
	Feature* GetProfile(Feature& p_feature);
	void SetProfile(Feature& p_feature, Feature* p_profile);
}
