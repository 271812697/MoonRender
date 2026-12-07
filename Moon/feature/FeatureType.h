#pragma once

// The document's name for a feature type - the single source of truth for it.
//
// It used to live inside MoonDocument's anonymous namespace, which meant the type of a feature
// was only knowable while writing a document. It is the key the feature system dispatches on
// (see docs/FeatureRebuild.md): a feature's data carries it (FeatureData::type), and the
// operations will be looked up by it once the Feature classes are gone.
//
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
