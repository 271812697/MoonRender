#pragma once
#include <gp_Dir.hxx>
#include <string>
#include "feature/FeatureRef.h"
#include "core/PickReference.h"
namespace Part {
	class TopoShape;
}
namespace MOON {
	class Feature;
	class ShapeHelper {
	public:
		ShapeHelper(FeatureRef feature);
		virtual ~ShapeHelper();
		
		void previewShape();
		void generateFinalShape();
		void clearPreviewShape();
		/** Shows the shape this feature is built on in place of the feature itself
		 * while its panel is open.
		 *
		 * The shape of a feature already contains the shape below - an operation
		 * carries its faces and edges over, names included - so a face picked for
		 * "up to face" or an edge picked for a fillet would be taken from the
		 * feature's own result and end up referencing the feature it is being built
		 * for. Rolling the tip back to the shape below leaves only what such a
		 * reference can be taken from on screen, which is what FreeCAD does while a
		 * feature is edited. Nothing happens for a feature that was never built. */
		void rollBackToBase();
		/** Puts the visibility back the way it was before rollBackToBase(). */
		void restoreFeature();
		void setFeature(FeatureRef feature);
		FeatureRef getFeature();
		void setFeatureSubValues(const std::vector<std::string>& subValues);
		
	protected:
		void onSelectAny();
		/** A picked sub-shape, as its feature reference. Tasks that only store references can
		 * act right away; a task that needs a derived value (a plane, an axis, a handle
		 * position) records a geometry query keyed by the reference and continues in its
		 * callback (see GeometryResultCallbacks). */
		virtual void onSelectEdge(const PickReference& p_edge);
		virtual void onSelectFace(const PickReference& p_face);
		/** A picked vertex: a point of the shape below, which is what a task that
		 * places something at an exact corner of it needs. */
		virtual void onSelectVertex(const PickReference& p_vertex);
		void setGenerateShapeName(const char* name);
		struct PreviewOption {
			bool isTransparent = true;
			float r=1.0f, g=0.0f, b=1.0f, a = 0.4f;
			bool isBlend = true;
			bool useDomainColor = true;
		};
		PreviewOption mPreviewOption;
		/// Find a valid face to extrude up to
		static void getUpToFace(
			Part::TopoShape& upToFace,
			const Part::TopoShape& support,
			const Part::TopoShape& sketchshape,
			const std::string& method,
			gp_Dir& dir
		);
	private:
		class Internal;
		Internal* mInternal = nullptr;
	};
}
