#pragma once
#include <memory>
#include <string>
#include <vector>

#include "core/geometry/GeometryHandles.h"
#include "feature/FeatureRef.h"
#include <Ecs/Entity.h>

namespace Ecs { class Scene; }

namespace MOON {
	class Feature;
	class FeatureBody {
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
		/** The body whose scene node is p_entity, or null. */
		static FeatureBody* OfEntity(::Ecs::Entity p_entity);
		/** The body that lists p_feature, or null. Membership is answered from the
		 * frontend handle lists, never from a pointer stored in the backend model. */
		static FeatureBody* Containing(Geometry::FeatureHandle p_feature);
		/** A name for a new body of this scene, based on p_base: "Body", then "Body001",
		 * "Body002" ... */
		static std::string UniqueName(const std::string& p_base);
		/** Takes the bodies of the scene out of the list: the loader puts the chain it is
		 * about to replace aside with this, and puts it back with Adopt() when the
		 * document cannot be read. */
		static std::vector<std::unique_ptr<FeatureBody>> TakeAll();
		static void Adopt(std::vector<std::unique_ptr<FeatureBody>> p_bodies);

		const std::string& GetName() const { return m_name; }
		/** Renames the body: the name is what the tree shows it as and what a document
		 * writes into its <Body> node, so the scene node is renamed with it. */
		void SetName(const std::string& p_name);
		/** The scene this body's node lives in, or null while there is none. */
		Ecs::Scene* GetScene() const;
		/** The body's own entity - the scene node it is shown as. A null entity while the
		 * body has no node yet ("New Project" makes the first body before the viewport
		 * exists). */
		::Ecs::Entity GetEntity() const { return m_entity; }
		virtual ~FeatureBody();
		void addFeatureHandle(Geometry::FeatureHandle p_feature);
		bool removeFeature(Geometry::FeatureHandle p_feature);
		void populateFeature(FeatureRef p_feature);
		/** The features of this body that depend on p_feature, directly or transitively, in
		 * chain order. Used to record a RebuildDependents command. */
		std::vector<Geometry::FeatureHandle> getDependentsToRebuild(
			Geometry::FeatureHandle p_feature) const;
		/** Rebuilds one feature's own chain (execute + refine + commit) with nothing it throws
		 * getting out. Dependents are rebuilt through populateFeature()/RebuildDependents. */
		void rebuildFeature(Geometry::FeatureHandle p_feature);
		Geometry::FeatureHandle getLastBaseFeature(Geometry::FeatureHandle p_feature);
		bool setBaseFeatureFor(FeatureRef p_feature);
		/** Moves a feature to another place in the chain. The order of the list is the
		 * chain; a move that would put a feature before something it is built from is
		 * refused. */
		bool moveFeature(Geometry::FeatureHandle p_feature, int p_index);
		/** The feature handles of the body, in the order they were created. This is what the
		 * body actually stores; the model objects live in the backend FeatureStore. */
		const std::vector<Geometry::FeatureHandle>& getFeatureHandles() const;
		/** The body's chain as handle references. */
		std::vector<FeatureRef> getFeatureRefs() const;
	private:
		std::string m_name;
		/** The scene node of this body; the features are its children. */
		::Ecs::Entity m_entity;
		class Internal;
		Internal* mInternal = nullptr;
	};
}
