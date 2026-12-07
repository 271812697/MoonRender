#pragma once
// A feature is one entity and its rows: the parameters, the links, the sub-shape references and
// the preview shape in FeatureData (feature/FeatureData.h); the shape in the Moon-side
// TopoShape manager; the pose in the scene's transform manager; the name and the visibility in
// the scene's Ecs::EntityInfoManager. It is NOT an Actor - the actor behind the entity is only
// how the shape is drawn (stage S4 of docs/FeatureRebuild.md): a plain anchor actor made with
// the feature and deleted with it, so the ECS rewrite can delete Actor later without touching
// what a feature is.
#include <Ecs/Entity.h>
// The tool-shape cache below is a Part::TopoShape by value, so the complete type has to be
// here rather than forward declared. FeatureData.h (the row that will hold it once the
// feature classes are gone) includes the same header for the same reason.
#include "TopoShape.h"

#include <string>
#include <vector>

namespace Core::SceneSystem { class Scene; }
namespace Core::ECS { class Actor; }

namespace MOON { 
	class SketcherObj;
	class FeatureBody;
	struct FeatureData;
	class Feature {
	public:
		Feature(const std::string& p_name,const std::string& tag);
		virtual ~Feature();
		virtual bool execute();

		// ---- the entity, and what the scene's rows say about it ---------------------------
		// Everything a feature is, is keyed by this entity; the methods below forward to the
		// rows (or ask the anchor actor) rather than keeping a copy, so there is one truth per
		// fact and a rename or a visibility change can never go stale.
		::Ecs::Entity GetEntity() const { return m_entity; }
		Core::SceneSystem::Scene* GetScene() const { return m_scene; }
		/** The editor-facing identity, read from the scene's row (Ecs::EntityInfoManager). */
		const std::string& GetName() const;
		const std::string& GetTag() const;
		void SetName(const std::string& p_name);
		void SetTag(const std::string& p_tag);
		bool IsSelfActive() const;
		bool IsActive() const;
		/** Switches the entity on or off, and with it the render anchors that hang under it. */
		void SetActive(bool p_active);
		/** Takes the render object out of the scene and deletes it (its three render anchors and
		 * the topology actors go with it). Every call site is on its way to deleting the feature,
		 * which is what a feature that was its own actor did for itself. */
		void RemoveFromScene();
		void setBaseFeature(Feature* f) {
			m_baseFeature = f;
			MirrorToFeatureData();
		}
		void setSubValues(const std::vector<std::string>& values) {
			subValues = values;
			MirrorToFeatureData();
		}
		/** The elements this feature refers to, as the task panels write them:
		 * "<Type>_<index>". */
		const std::vector<std::string>& getSubValues() const { return subValues; }
		/** The mapped names each of those was resolved to (see resolveBaseSubShape).
		 * A document carries them so a reference keeps working across a save/load just
		 * as it does across a recompute. */
		const std::vector<std::vector<std::string>>& getReferenceNames() const {
			return m_referenceNames;
		}
		/** The same, writable: a type whose operation is a free function (feature/FeatureOps.h)
		 * fills the names in as it resolves its references. */
		std::vector<std::vector<std::string>>& referenceNames() { return m_referenceNames; }
		void setReferenceNames(const std::vector<std::vector<std::string>>& p_names) {
			m_referenceNames = std::move(p_names);
			MirrorToFeatureData();
		}
		/** The feature this one is built on, or null for the first of its body.
		 *
		 * Read through the row (FeatureData::base is an entity) with the member as the
		 * fallback, the same way FeatureBody::getFeatures() reads its chain: while the two
		 * are kept in step this returns the same thing it always did, and if a mutation ever
		 * forgets to mirror, the member is what answers. */
		Feature* getBaseFeature();
		/** The body this feature belongs to: the chain it is part of, and the one that
		 * rebuilds it. It is the body that was active when the feature was made, which is
		 * how a feature lands in the body the user is working in. */
		FeatureBody* getBody();
		const FeatureBody* getBody() const;
		/** The body this feature is in is going away, so the feature forgets it: it is
		 * not part of a chain from here on, and - what matters - it will not reach for a
		 * body that is no longer there when it goes itself (see Feature::~Feature).
		 *
		 * A body is dropped before the features it holds: the application lets the
		 * bodies go while its scene is still up, and the features are actors of that
		 * scene, so they go with it, after. Whoever drops a body tells its features
		 * with this. */
		void forgetBody();
		/** The shape another feature should model with: this feature's stored topology
		 * with its own pose applied.
		 *
		 * The stored shape already carries the placement of the operation - a sketch
		 * carries the placement of its plane, for instance - while the transform of the
		 * actor is the pose the feature was given from the outside (the property panel,
		 * the primitive dragger, ...) *inside the frame of its body*. Drawing applies
		 * that pose through the actor matrices, so modeling has to apply it here too:
		 * otherwise moving a feature would move only what is drawn, and everything
		 * built on top of it would stay where it was.
		 *
		 * What is applied is the pose inside the body, not the full world matrix: the
		 * placement of the body node moves the body as a whole (see
		 * applyWorldTransform), it is not part of what the features hand to each other.
		 *
		 * Every consumer of a feature goes through this - getBaseTopoShape(),
		 * resolveBaseSubShape() and ResolveSubShapeRef() - so a reference always lands on
		 * the shape as it is seen, whatever kind of feature it points at. */
		Part::TopoShape getWorldTopoShape();
		/** The same, for the consumers that hold a shape of their own rather than the
		 * actor's: a sketch keeps the face it produced on the sketch object, not on the
		 * feature, and the profile of a pad is taken from there. Applies the pose the
		 * feature has inside its body, the body's own placement left out; does nothing
		 * while the feature sits at the origin of that frame with no scale. */
		static void applyWorldTransform(Feature& p_feature, Part::TopoShape& p_shape);
		Part::TopoShape getBaseTopoShape();
		Part::TopoShape getBaseTopoFaceShape();
		std::vector<Part::TopoShape> getBaseTopoFaceShapes();
		Part::TopoShape getBaseTopoEdgeShape();
		std::vector<Part::TopoShape> getBaseTopoEdgeShapes();
	    Part::TopoShape& getPreviewShape();
		/** Hands the shape this feature produced to the actor.
		 *
		 * The mapped names of that shape are what a feature above resolves its
		 * references against. A shape that arrives without them - the raw shape
		 * overload of setShape() resets the element map - turns every reference to
		 * this feature into a position in its enumeration, which the next recompute
		 * is free to move. The warning logged here is what makes that visible instead
		 * of leaving it to be discovered as a reference that points at the wrong
		 * element months later. */
		void setResultShape(Part::TopoShape p_shape);
		/** Whether the shape this feature hands on is refined - the faces and edges
		 * that share one geometry merged into a single element.
		 *
		 * A pad built up to a face, for instance, fuses two coplanar faces and shows
		 * their seam until the shape is refined. FreeCAD has the same thing as the
		 * "Refine" property of its features, on by default.
		 *
		 * It belongs in setResultShape() rather than in the task panel: a document
		 * that is read back rebuilds its chain with execute() alone, so a refinement
		 * left to the panel made the saved model and the loaded one differ. */
		virtual bool isRefineActive() const { return true; }
		/** Merges the faces and edges of the shape this feature holds that share one
		 * geometry into single elements. Called when the result is committed (see
		 * makeDone), not on every recompute: execute() also runs while a task panel
		 * is dragged, and the shape it produces there is only displayed. */
		void refineResultShape();
		/** The sketch the shape of this feature was built from, if the chain below
		 * has one.
		 *
		 * A transform feature - a pattern or a mirror - normally turns, moves or
		 * reflects inside the plane of the sketch its body was made of, so this is
		 * where those features look for their axis, plane or directions. The first
		 * feature of the chain that was built from a profile wins: for a pad that is
		 * the sketch the pad was made of, and the features stacked on it only pass
		 * through here. The sketch the user is editing is used when nothing in the
		 * chain has one. */
		SketcherObj* findBaseSketch();
		/** The material this feature added to, or removed from, the shape below it.
		 *
		 * A transform feature in its "feature" mode patterns this instead of the
		 * whole body: the copies are fused or cut back onto the base, which is what
		 * keeps the instances attached to one and the same body.
		 *
		 * Features that change the shape as a whole (thickness) or that build no
		 * solid of their own (a sketch, a datum, the transform features themselves)
		 * have no such material, and return a null shape - which is the default.
		 *
		 * The shape itself is the `toolShape` below: every feature that produces material
		 * keeps it there, so the cache has one home instead of one per class (stage S5,
		 * docs/FeatureRebuild.md - a class that is only its data cannot hold it). */
		virtual Part::TopoShape getToolShape();
		/** True when the tool shape is material to take away from the base rather
		 * than to add to it. */
		virtual bool isToolSubtractive() const { return false; }
		/** The material of the last build: a cache, not a parameter, which is why it is
		 * here rather than in the feature's row. */
		Part::TopoShape toolShape;
		void makeDone();
		/** The feature's own row (feature/FeatureData.h), made on demand.
		 *
		 * The parameters and the links live there now, so this is what a task panel and a
		 * document read and write them through. The typed accessors that used to sit on the
		 * feature classes go away with the classes themselves: a feature that has no class
		 * of its own any more still has a type in this row, and its operations are looked up
		 * by it (feature/FeatureOps.h). */
		FeatureData* Data();
		/** Resolves one entry of subValues against the *current* shape of the base
		 * feature.
		 *
		 * The entry stored by the task panels is "<Type>_<index>" ("Edge_3"), a
		 * position in the enumeration of the base shape - and a recompute is free
		 * to change that order, which is what used to break a reference. The first
		 * time a reference is resolved its mapped name is remembered and used from
		 * then on, with the index kept as the fallback.
		 *
		 * Public because the operations are free functions now (feature/FeatureOps.h):
		 * a feature's own execute() was the only caller that mattered, and it is on its
		 * way out of the class.
		 */
		Part::TopoShape resolveBaseSubShape(int p_index);
	protected:
		/** Writes this feature's data into its row in MOON::EcsContext's FeatureManager
		 * (feature/FeatureData.h): identity, links (base/body as entities), the sub-shape
		 * references and where an imported shape came from. The members below are still
		 * the source of truth until the flip (stage S3 in docs/FeatureRebuild.md); this
		 * keeps the data model in step so the flip is a change of direction, not of shape. */
		void MirrorToFeatureData();
		/** The feature a link entity stands for, or null when it does not resolve.
		 *
		 * The links only some features have - a profile, a pipe's spine, a helix's axis,
		 * a pattern's originals, a loft's sections, a pad's up-to-face - are entities in
		 * their rows (FeatureData, FeatureLinkData). This turns one back into the feature
		 * it names, through the scene this feature lives in, the way getBaseFeature() does.
		 * The caller keeps its member as the fallback: a feature a task panel has rolled
		 * back out of the scene resolves to nothing, and dropping the link then would
		 * shorten the chain under the user's hands. */
		Feature* resolveLink(::Ecs::Entity p_entity) const;
		/** The same for a list: the rows that resolve, or - when fewer resolve than the
		 * member list holds - nothing at all, so the caller can fall back to the member.
		 * That is the rule FeatureBody::getFeatures() follows, and for the same reason: one
		 * missed mirror must not silently shorten a list the user built. */
		bool resolveLinks(
			const std::vector<::Ecs::Entity>& p_entities,
			std::vector<Feature*>& p_out) const;
		Feature* m_baseFeature = nullptr;
		/** The body whose chain this feature is part of (see getBody). */
		FeatureBody* m_body = nullptr;
		std::vector<std::string> subValues;
		/** Every mapped name each entry of subValues is known by, filled in on the
		 * first use. One element can carry several names (the one it got from its
		 * creator plus the ones later operations added), and which of them survives
		 * a recompute depends on the operations downstream: a letter box that had a
		 * single name while the profile had one curve only exposes the tagged one
		 * once the profile grows a second curve. Remembering all of them keeps the
		 * reference resolvable either way. */
		std::vector<std::vector<std::string>> m_referenceNames;
	private:
		bool hasInTree = false;
		/* The pimpl is gone: it held nothing but the preview shape, which is part of the
		 * feature's row now (see feature/FeatureData.h). */
		/** The entity this feature is, and the scene its rows live in - what everything above
		 * is keyed by. */
		::Ecs::Entity m_entity;
		Core::SceneSystem::Scene* m_scene = nullptr;
		/** The actor that draws the entity: made with the feature, deleted with it, and never
		 * part of what a feature is (see the top of this header). */
		Core::ECS::Actor* m_anchor = nullptr;
	};
	class Feature3D :public Feature {
	public:
		Feature3D(const std::string& p_name, const std::string& tag)
			:Feature(p_name, tag)
		{

		}
		virtual Part::TopoShape getToolShape()override;
		virtual bool isToolSubtractive() const override { return false; }
		/** The file the shape was read from, empty for a shape that was made here: what a
		 * shape on its own is shown by. A document cannot write a shape, so it writes
		 * where the shape came from and the feature reads it again when the document is
		 * opened (see execute). */
		void SetSourcePath(const std::string& p_path) { m_sourcePath = p_path; }
		const std::string& GetSourcePath() const { return m_sourcePath; }
		/** Reads the file again when there is no shape - which is what an opened document
		 * finds, its imported shapes not being in the document at all - and leaves a
		 * shape that is already there alone, so a recompute does not read the file again. */
		virtual bool execute() override;
	private:
		std::string m_sourcePath;
	};
	class DatumFeature :public Feature
	{
	public:
		DatumFeature(const std::string& p_name, const std::string& tag)
			:Feature(p_name, tag)
		{

		}
	};
}
