#pragma once
#include <vector>
#include <string>
#include <Ecs/Entity.h>
#include "core/PickReference.h"
#include "feature/FeatureRef.h"

namespace Part {
    class TopoShape;
}
namespace MOON
{
    class Feature;
    /** The query side of the editor object: what is selected, and which feature a picked
     * sub-shape belongs to.
     *
     * Everything here is asked and answered by entity (stage C of docs/FeatureRebuild.md): a
     * selection is an entity, a feature is its row, and the editor object behind an entity is only
     * how it is drawn. The one place an actor is still resolved is the shape handle, which sits on
     * the actor the entity is drawn through. */
    class ViewTool {
    public:
        /** The entity of the last selection, null when nothing is selected (or it is gone). */
        static ::Ecs::Entity GetLatestSelectedEntity();
        static bool getSelectedTopoShape(std::vector<Part::TopoShape>&topo);
        /** The picked topology leaf as a feature reference (entity + owner feature + sub-shape
         * name). Pure scene/ECS lookup: it never asks the geometry thread for a shape. */
        static bool getSelectedPickReference(PickReference& p_out);
        static FeatureRef getSelectedFeature();
        static bool getSelectedBasedFeature(FeatureRef& f, std::vector<std::string>& subValues);
        /** Resolves one entity of the scene to the feature that owns it plus the
         * reference of the sub-shape it stands for ("Edge_3", "Face_1", ...).
         * The topology leaves (the Face_ and Edge_ entities) live at an arbitrary
         * depth below the feature, so the whole parent chain is walked. */
        static bool GetEntityBasedFeature(
            ::Ecs::Entity entity,
            FeatureRef& f,
            std::string& subValue);
        /** Creates the actor a bare shape is drawn through and answers with its entity. */
        static ::Ecs::Entity CreateTopoEntity(const Part::TopoShape& topo,const char* name=nullptr);
    };
}
