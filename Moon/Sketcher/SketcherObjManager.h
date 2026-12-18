#pragma once
#include <vector>
#include "feature/FeatureRef.h"
namespace MOON {
	class SketcherObj;
	class SketcherObjManager {
	public:
		static SketcherObjManager& instance();
		~SketcherObjManager();
		/** Makes a new sketch feature and registers it. */
		FeatureRef CreateSketcherFeature();
		/** The sketch being drawn in, and the last one that was made: the drawing tools ask
		 * for the first, the modelling panels for the second. */
		FeatureRef GetCurrentActiveSketcherFeature();
		FeatureRef GetLastSketcherFeature();
		SketcherObj* GetCurrentActiveSketcherObj();
		/** The business-side sketch object of a sketch feature, or null when the feature is
		 * not a sketch. SketcherObj is created, edited and solved here (the sketch business
		 * side), keyed by the sketch feature's handle. */
		SketcherObj* GetSketchObject(FeatureRef p_feature) const;
		/** Like GetSketchObject, but for a feature that builds on a sketch: the sketch the
		 * feature's base chain uses as profile. */
		SketcherObj* GetSketchObjectUnder(FeatureRef p_feature) const;
		void setCurrentActiveSketcherFeature(FeatureRef obj);
		/** Registers a sketch feature this manager does not know yet: a document hands
		 * over the sketches it read, so that the drawing tools (which ask this manager
		 * for the current sketch) find them. Does nothing for one it already has. */
		void addSketcherFeature(FeatureRef p_feature);
		/** Forgets a sketch feature that is about to be deleted. */
		void removeSketcherFeature(FeatureRef p_feature);
		/** Builds the sketch's final TopoShape and profile face and hands them to the
		 * sketch feature (SetSketchResult). This is the boundary between the sketch
		 * business side and the feature system. */
		bool CommitFeatureShape(FeatureRef p_feature);
		/** Pattern/mirror axis and plane derivation from the sketch plane. The sketch
		 * plane belongs to the sketch business side; it is turned into plain gp_Ax1/gp_Ax2
		 * values before being stored on the feature. */
		bool ApplySketchAxis(FeatureRef p_feature, int p_axis);
		bool ApplySketchDirection(FeatureRef p_feature, int p_direction, int p_axis);
		bool ApplySketchPlane(FeatureRef p_feature, int p_plane);
		/** Re-applies sketch-derived pattern/mirror axes after the sketch was committed,
		 * before its dependents are rebuilt. Only features whose base sketch is p_sketchFeature
		 * and whose axis/plane mode still comes from the sketch are touched. */
		bool RefreshSketchDerivedFeatures(FeatureRef p_sketchFeature);
	private:
		class SketcherObjManagerInternal;
		SketcherObjManagerInternal* mInternal = nullptr;
		SketcherObjManager();
	};
}
