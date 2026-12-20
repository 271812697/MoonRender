#pragma once
#include <vector>
namespace MOON {
	class Feature;
	class SketcherObj;
	class SketcherObjManager {
	public:
		static SketcherObjManager& instance();
		~SketcherObjManager();
		/** Makes a new sketch feature and registers it. */
		Feature* CreateSketcherFeature();
		/** The sketch being drawn in, and the last one that was made: the drawing tools ask
		 * for the first, the modelling panels for the second.
		 *
		 * A Feature*, not a SketcherFeature*: a sketch has no class of its own any more (stage
		 * S5 of docs/FeatureRebuild.md), and its object is read with
		 * FeatureOps::SketcherObjectOf. */
		Feature* GetCurrentActiveSketcherFeature();
		Feature* GetLastSketcherFeature();
		SketcherObj* GetCurrentActiveSketcherObj();
		void setCurrentActiveSketcherFeature(Feature* obj);
		/** Registers a sketch feature this manager does not know yet: a document hands
		 * over the sketches it read, so that the drawing tools (which ask this manager
		 * for the current sketch) find them. Does nothing for one it already has. */
		void addSketcherFeature(Feature* p_feature);
		/** Forgets a sketch feature that is about to be deleted. */
		void removeSketcherFeature(Feature* p_feature);
		std::vector<SketcherObj*> GetAllSketcherObjs();
	private:
		class SketcherObjManagerInternal;
		SketcherObjManagerInternal* mInternal = nullptr;
		SketcherObjManager();
		SketcherObj* CreateSketcherObj();
	};
}
