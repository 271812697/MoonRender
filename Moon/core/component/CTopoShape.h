#pragma once
#include <vector>
#include <memory>
#include <string>
#include <Ecs/Entity.h>
#include "core/component/TopoShapeData.h"

namespace Part {
	class TopoShape;
	class TopoShapeManager;
}
namespace Core::ECS { class Actor; }
namespace Core::SceneSystem { class Scene; }
namespace Core::ECS::Components
{
	/** The topology shape of an entity.
	 *
	 * It is a handle: the state (Part::TopoShapeData - the shape, the batched meshes it built,
	 * the leaf entities, the colour table) lives in MOON::EcsContext's Part::TopoShapeManager,
	 * one row per entity, and while the entity is not in a scene it lives in the staging member
	 * below. Exactly the shape CCamera and the other ECS-backed components have (see
	 * docs/ECS-Handoff.md §5): the component keeps the behaviour, the manager keeps the data. */
	class CTopoShape
	{
	public:
		/** The handle belongs to an entity of a scene (stage C of docs/FeatureRebuild.md): what it
		 * used to ask the editor object - the scene, the name, the tag, the render anchors - it
		 * asks the rows now, which is what makes the shape reachable from an entity alone. */
		CTopoShape(::Ecs::Entity p_entity, Core::SceneSystem::Scene* p_scene);
		~CTopoShape();
		::Ecs::Entity GetEntity() const { return m_entity; }
		Core::SceneSystem::Scene* GetScene() const { return m_scene; }
		/** The name/tag of the entity, from the scene's row (see Ecs::EntityInfoOps). */
		std::string GetName() const;
		std::string GetTag() const;
		/** The child entity with that name, or a null entity: the render anchors are children of
		 * the entity (AllFaces / AllEdges / AllVertices). */
		::Ecs::Entity ChildOf(const char* p_name) const;
		HighLightOption& getHightLightOption();
		void switchHighLightMode(HighLightOption::Mode mode);
		/** The colour the faces of this shape are drawn with.
		 *
		 * A shape's colour is part of the shape, not of the renderer: it is what a
		 * feature carries around and what a document writes into the file. It is put
		 * on the u_Albedo uniform of the face material of the render anchor below the
		 * actor ("AllFaces") - the very uniform the material panel of that actor
		 * edits, and the very material TopoActor() makes for the actor. There is one
		 * material, so nothing here makes a second one.
		 *
		 * Reading gives back what the material holds when there is a material, so a
		 * colour edited in the material panel is seen here too. */
		Maths::FVector4 GetColor() const;
		/** Sets that colour. The material is updated right away unless the render
		 * anchors are not there yet (see ApplyColor). */
		void SetColor(const Maths::FVector4& p_color);
		/** Puts the colour back onto the material. The component is made before the
		 * render anchors of its actor are, so a colour that arrives earlier has
		 * nowhere to go until this runs - TopoActor() calls it once the material
		 * exists. */
		void ApplyColor();
		/** The per-face colour table - one entry per face domain - and the overrides the
		 * hover and the selection put on top of it.
		 *
		 * It used to live in a `CBatchMeshTriangle` component on the "AllFaces" child. That
		 * component existed for nothing else, so the table moved in here, next to the shape
		 * it colours. What it feeds is the "domainColorTex" texture buffer of the face
		 * material (slot 0); the upload is deferred to the next OnUpdate, because allocating
		 * it is a GL call. */
		void SetDomainColors(const std::vector<Maths::FVector4>& p_colors);
		void SetDomainCandidates(const std::vector<int>& p_faceIndices);
		void SetDomainSelectColor(const Maths::FVector4& p_color);
		void SetDomainHoverColor(int p_faceIndex, const Maths::FVector4& p_color);
		void ClearDomainHoverColor();
		void OnUpdate(float p_deltaTime);
		void OnStart();
		/** Takes the row in the Moon-side manager and copies the staged state into it. */
		void OnAttachToScene(Core::SceneSystem::Scene& p_scene);
		/** Copies the row back into the staging member and releases it. */
		void OnDetachFromScene();
		void updateChildBuffer();
		std::vector<std::pair<int, int>>GetChildMeshInfo();
		void setChildsMeshTransParent(const std::vector<int>& childs,bool updateBuffer=true);
		Part::TopoShape& GetTopoShape();
		Part::TopoShape GetTopoFace(int childFaceId);
		Part::TopoShape GetTopoEdge(int childFaceId);
		Part::TopoShape GetTopoVertex(int childVertexId);
		void hoverChild(int childId);
		void selectChildFaces(const std::vector<int>&childIds);
		void hoverChildLine(int childId);
		void selectChildLines(const std::vector<int>&childIds);
		void hoverChildVertex(int childId);
		void selectChildVertex(const std::vector<int>&childIds);
		void clearHover();
		void clearHoverLine();
		void clearSelectLines();
		void clearHoverVertex();
		void clearSelectVertex();
		void discretizationFaceShape();
		void discretizationEdgeShape();
		void discretizationVertexShape();
		void discretizationShape();
	private:
		/** The state of this shape: the manager's row while attached, the staging copy while
		 * not. A row can be released and taken again (an actor can leave a scene and come
		 * back), so the row is resolved through the manager every time rather than cached. */
		Part::TopoShapeData& D();
		Part::TopoShapeData const& D() const;
		void updateChildMesh();
		void updateEdgeMesh();
		void updateVertexMesh();
		void rebuildTopologyTree();
		/** Writes the colour table (defaults + candidates + hover) into the face material. */
		void ApplyDomainColors();
		/** The line segments of one edge of the batched line mesh, in the shape's own space.
		 * It reads the edge ranges the discretization keeps, so nothing has to be kept on
		 * the "AllEdges" child for it (that is what CBatchMeshLine used to hold). */
		std::vector<Maths::FVector3> EdgeLineSegments(int p_edgeIndex) const;
		/** The topology group entity (Faces / Edges / Vertices, or Solid_k / Shell_k), made when it
		 * is not there yet. Entities, not editor objects: the leaves hang off these by parent row. */
		::Ecs::Entity getOrCreateTopoGroup(int shellIndex, const std::string& fallbackName);

		/** The entity this handle belongs to, and the scene it lives in (null while the shape is
		 * staged outside one, e.g. a preview discretized before it joins). */
		::Ecs::Entity m_entity;
		Core::SceneSystem::Scene* m_scene = nullptr;
		Part::TopoShapeManager* m_manager = nullptr;
		/// The row in m_manager. 0 while detached (then m_staging holds the state).
		uint32_t m_instance = 0;
		/// The state while the entity is not in a scene; always valid, so D() has something to
		/// answer with before the first attach and after a detach.
		std::unique_ptr<Part::TopoShapeData> m_staging;
	};
}
namespace MOON
{
	/** The topology-shape handle of an actor, or nullptr when it has none.
	 *
	 * Stage S6 of docs/FeatureRebuild.md: the handle belongs to MOON::TopoActor (a member), not to
	 * a component store; stage C indexes it by entity, so the entity form below survives the actor.
	 * Declared here because every caller of the shape already includes this header. */
	Core::ECS::Components::CTopoShape* TopoShapeHandleOf(::Core::ECS::Actor* p_actor);

	/** The topology-shape handle of an entity, or nullptr when it has none. The form that needs no
	 * editor object - what the stage C call sites move to (docs/FeatureRebuild.md). */
	Core::ECS::Components::CTopoShape* TopoShapeHandleOf(
		Core::SceneSystem::Scene& p_scene, ::Ecs::Entity p_entity);
}
