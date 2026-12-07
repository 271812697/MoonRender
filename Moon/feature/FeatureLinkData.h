#pragma once

// The "capability rows" of the feature system: the links a feature keeps to other
// features, as rows of their own.
//
// docs/FeatureRebuild.md (stage "S5 wrap-up") splits a feature's data three ways: the
// parameters, which every feature has (FeatureData::parameters), the links every feature
// has (base, body, profile, spine - FeatureData), and these: the links only some features
// have. A pattern owns a list of originals, a loft owns its sections, a helix may own the
// datum line it winds around, and a pad may own a face it extrudes up to.
//
// Put in FeatureData they would cost every feature a vector per capability. Put in rows of
// their own, a feature only carries what it actually has - which is what the plan means by
// "capabilities are small rows, not inheritance".
//
// A row is keyed by the entity of the feature that owns the capability, like every other
// row. Nothing here is read yet: the members are still the source of truth, and these rows
// are kept in step by MirrorLinks() (see feature/FeatureLinks.h) until the reads flip.

#include <Ecs/Entity.h>

#include <memory>
#include <string>
#include <vector>

namespace MOON
{
	class SketcherObj;
	/** The features whose material a transform feature repeats ("originals"). Used by
	 * MirrorFeature, PolarPatternFeature and LinearPatternFeature in their "feature"
	 * mode. */
	struct RepeatData
	{
		std::vector<::Ecs::Entity> originals;
	};

	/** The sections a loft runs through, after its profile - which travels as the feature's
	 * profile link. */
	struct SectionsData
	{
		std::vector<::Ecs::Entity> sections;
	};

	/** The datum line a helix winds around, when one was given for its axis. */
	struct AxisLinkData
	{
		::Ecs::Entity axis;
	};

	/** The "up to face" reference of a pad or pocket: the feature it was picked on, the
	 * name of the element inside it ("Face_3"), and the mapped names that name resolved to.
	 * A reference, not a shape: writing the shape would freeze the geometry at the day it
	 * was picked. */
	struct UpToFaceData
	{
		::Ecs::Entity feature;
		std::string reference;
		std::vector<std::string> names;
	};

	/** The sketch object of a sketch feature: the curves the user drew and the faces the face
	 * maker built from them (see SketcherObj).
	 *
	 * Neither a link nor a parameter: it is the geometry itself, which is why it lives in a row
	 * of its own instead of in FeatureData. A shared pointer because the sketch object outlives
	 * individual recomputes and is handed out to whoever reads it. */
	struct SketchData
	{
		std::shared_ptr<SketcherObj> object;
	};
}
