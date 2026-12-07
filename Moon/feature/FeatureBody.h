#pragma once
#include <memory>
namespace Core::ECS {
	class Actor;
}
#include <string>
#include <vector>

#include <Ecs/Entity.h>

namespace MOON { 
	class Feature;
	/// The body's data row (feature/BodyData.h): the chain of entities and the name.
	struct BodyData;
	class FeatureBody  {
	public:
		FeatureBody(const std::string& p_name);
		/** Every body of the current scene, in the order they were made. */
		static const std::vector<FeatureBody*>& All();
		/** Makes a body, lists it and makes it the active one. */
		static FeatureBody* Create(const std::string& p_name);
		/** The body a feature created now joins, and the one the panels edit. Null when
		 * the scene has no body yet, in which case the caller makes one. */
		static FeatureBody* Active();
		static void SetActive(FeatureBody* p_body);
		/** The body whose scene node p_anchor is, or null: the tree uses it to make the
		 * body the user clicked the active one. */
		static FeatureBody* Of(const Core::ECS::Actor* p_anchor);
		/** The body with this entity, or null. A feature's body is an entity in its row
		 * (FeatureData::body), so this is how it gets back to the editor object. */
		static FeatureBody* OfEntity(::Ecs::Entity p_entity);
		/** A name for a new body of this scene, based on p_base: "Body", then "Body001",
		 * "Body002" ... the way FreeCAD numbers them, so a scene with several bodies has
		 * names that tell them apart. */
		static std::string UniqueName(const std::string& p_base);
		/** Takes the bodies of the scene out of the list: the loader puts the chain it is
		 * about to replace aside with this, and puts it back with Adopt() when the
		 * document cannot be read. */
		static std::vector<std::unique_ptr<FeatureBody>> TakeAll();
		static void Adopt(std::vector<std::unique_ptr<FeatureBody>> p_bodies);

		/** Read from the body's row (BodyData::name) once it has one. */
		const std::string& GetName() const;
		/** Renames the body: the name is what the tree shows it as and what a document
		 * writes into its <Body> node, so the scene node is renamed with it. */
		void SetName(const std::string& p_name);
		/** The actor this body is shown as, and the parent its features hang under. It is
		 * the body's own entity (BodyData::anchor), resolved through the scene. */
		Core::ECS::Actor* GetAnchor() const;
		/** The body's own entity - the scene node it is shown as, and the key of its row.
		 * A null entity while the body has no node yet ("New Project" makes the first body
		 * before the viewport exists). */
		::Ecs::Entity GetEntity() const { return m_entity; }
		virtual ~FeatureBody() ;
		void addFeature(Feature* feature);
		bool removeFeature(Feature* feature);
		void populateFeature(Feature* feature);
		/** Rebuilds one feature - execute() and makeDone() - with nothing it throws
		 * getting out: the propagation runs from makeDone(), so there is no caller left
		 * to catch anything (see populateFeature). */
		void rebuildFeature(Feature* feature);
		Feature* getLastBaseFeature(Feature* feature);
		bool setBaseFeatureFor(Feature* feature);
		/** Moves a feature to another place in the chain.
		 *
		 * The order of the list *is* the chain: a 3D feature is stacked on the one
		 * before it, and a document stores the features in this order. So a move
		 * re-derives the bases from the new order and rebuilds everything from the
		 * new place on.
		 *
		 * A move that would put a feature before something it is built from - the
		 * shape below it, its profile, a pipe's path, the face a pad ends at, the
		 * instances a pattern repeats - is refused: none of those can be resolved
		 * from a feature that has not been built yet.
		 *
		 * @return true when the feature moved. */
		bool moveFeature(Feature* feature, int p_index);
		/** The features of the body, in the order they were created: that order is the
		 * chain, and it is what a document stores.
		 *
		 * Returned by value: the chain is the body's row now (BodyData::chain, entities),
		 * so the list is translated on every call - and a by-value list cannot be
		 * invalidated by a nested call the way a cached one could. */
		std::vector<Feature*> getFeatures() const;
		/** Puts a whole chain in place, without executing it: the caller rebuilds the
		 * features itself (see MoonDocument::open). */
		void setFeatures(const std::vector<Feature*>& p_features);
		/** Drops every feature: their actors leave the scene with them (the render
		 * anchors and topology actors they spawned go too). */
		void clear();
		/** The editor object behind a chain entry (the chain stores entities).
		 *
		 * Public because a link is resolved through the body as well as through the scene: a
		 * task panel rolls a feature out of the scene while it is open, and the chain still
		 * names it (see FeatureLinks::ResolveLinkIn). */
		Feature* FeatureOfEntity(::Ecs::Entity p_entity) const;
	private:
		/** The body's row in MOON::EcsContext's BodyManager, keyed by its anchor's entity
		 * (see docs/FeatureRebuild.md). Returns false while there is no anchor - a body made
		 * before the scene exists gets its row when its node appears. */
		bool EnsureBodyRow();
		/** The row, or null while the body has no scene node yet. */
		BodyData* Row() const;
		/** Writes the body's state into its row: name, anchor and the chain (as entities).
		 * The old members are still written as well until the flip is complete (see
		 * getFeatures/GetName, which already read the row). */
		void MirrorToBodyData();

		/** The name, until the body has a row: a body made before its scene exists ("New
		 * Project") has nowhere else to keep it, so it is kept here and copied into the row
		 * when the row appears. Read through GetName(), never directly. */
		std::string m_name;
		/** The body's own entity - the scene node it is shown as, and the key of its row in
		 * the Moon-side BodyManager. 0 until that node is made. */
		::Ecs::Entity m_entity;
		class Internal;
		Internal* mInternal = nullptr;
	};
}
