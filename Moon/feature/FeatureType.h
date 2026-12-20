#pragma once

// The document's name for a feature type - the single source of truth for it.
//
// With the feature class hierarchy restored, the type of a feature is its concrete class.
// The names are the ones the files already carry ("ExtrudeFeature", ...), so nothing changes on
// disk and an old document reads the same way.

namespace MOON
{
	class Feature;

	/// The type name of a feature, or nullptr when it has none (an object that is a feature in
	/// name only). The caller decides whether that is an error: a document leaves such a
	/// feature out of the file, with a warning.
	const char* FeatureTypeOf(Feature const* p_feature);
}
