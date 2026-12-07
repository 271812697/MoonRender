#pragma once

// The three actors a topology shape is drawn through: "AllFaces", "AllEdges" and "AllVertices",
// each carrying a batched mesh and the CAD material it draws with. Which layer one of them is,
// is its name (see LayerOf) - the picking pass reads that.
//
// They used to be built by TopoActor's constructor, which meant "how a shape is drawn" lived
// inside the class a *feature* was. It is parameterised by the actor that owns them now, so the
// owner can be a feature (today) or a plain anchor actor behind an entity (stage S4 of
// docs/FeatureRebuild.md) without this code changing.

#include <Ecs/Entity.h>
#include <string>

namespace Core::SceneSystem { class Scene; }

namespace Core::ECS
{
	class Actor;
}

namespace MOON
{
	namespace TopoRenderAnchor
	{
		/** Which layer of a topology shape one of the three children draws.
		 *
		 * It used to be a CTopoRenderAnchor component on the child; the layer is read from the
		 * entity's row instead (the children are named after their layer, which is what Of() and
		 * the tree already rely on), so stage S6's component plumbing is one class smaller. */
		enum class ELayer
		{
			Faces,
			Edges,
			Vertices
		};

		/// The three names the children are made with - what Of() finds them by and what the tree
		/// shows, and so what LayerOf() recognises.
		constexpr const char* kFacesName = "AllFaces";
		constexpr const char* kEdgesName = "AllEdges";
		constexpr const char* kVerticesName = "AllVertices";

		/** The layer p_entity draws, when it is one of the three render anchors.
		 *
		 * @param p_scene the scene the entity is in (the name comes from its entity row).
		 * @param p_entity the entity of a drawable.
		 * @param p_layer set to the layer when the answer is true.
		 * @return false for anything that is not one of the three anchors - the picking pass asks
		 * this of every drawable, so "not a topology anchor" has to be an answer, not an error. */
		bool LayerOf(
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity,
			ELayer& p_layer);

		/// The three children, as the owner keeps them.
		struct Anchor
		{
			Core::ECS::Actor* faces = nullptr;
			Core::ECS::Actor* edges = nullptr;
			Core::ECS::Actor* vertices = nullptr;

			bool IsValid() const
			{
				return faces != nullptr && edges != nullptr && vertices != nullptr;
			}
		};

		/** Makes the three children under p_owner and gives them their meshes and materials.
		 *
		 * p_owner has to be in a scene already: the children are created through it, and their
		 * model names carry its id (a shape's face mesh and its edge mesh must not collide with
		 * another shape's).
		 * @param p_owner the actor the three hang under, already added to its scene.
		 * @param p_name the owner's name, which the models are named after. */
		Anchor Create(Core::ECS::Actor& p_owner, const std::string& p_name);

		/** The three children of whatever actor the scene shows p_entity as, made once.
		 *
		 * This is the form stage S4 needs: the anchor of an entity is asked for by entity, not
		 * built by the class that happens to own it today. It is idempotent - a feature whose
		 * anchor is already there (a recompute, a document read twice) gets the same three back -
		 * which is what lets the owner change from "the feature actor" to "an anchor actor the
		 * scene keeps per entity" without touching this file.
		 * @param p_scene the scene the entity is in.
		 * @param p_entity the entity to draw; its actor is the owner.
		 * @param p_name the owner's name, used for the model names. */
		Anchor EnsureForEntity(
			Core::SceneSystem::Scene& p_scene,
			::Ecs::Entity p_entity,
			const std::string& p_name);

		/** Drops the meshes of the three children, leaving the children themselves in place - what
		 * a recompute does before the new shape is discretized into them. */
		void ClearModels(Anchor const& p_anchor);

		/** The same three, looked up under an owner that already has them (a shape that came back
		 * from a document, or one whose anchor outlived the call that made it). */
		Anchor Of(Core::ECS::Actor& p_owner);

		/** The owner of p_anchor, walking up one step: the anchor actor an entity is drawn as is
		 * the parent of these three. */
		Core::ECS::Actor* OwnerOf(Core::ECS::Actor& p_anchor);
	}
}
