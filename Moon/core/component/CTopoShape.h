#pragma once
#include <vector>
#include <memory>
#include <string>
#include <cstdint>
#include <Ecs/Entity.h>
#include "core/component/TopoShapeViewData.h"
#include "TopoShape.h"

namespace Core { class Engine; }
namespace Ecs { class Scene; }
namespace Core::ECS::Components
{
	/** The external presentation/picking controller of one entity's topology shape.
	 *
	 * The Part::TopoShape itself belongs to the Feature (feature/Feature.h); the entity reaches
	 * it through FeatureManager. This class owns only what is needed to draw and pick that
	 * shape: the batched meshes, the topology entities it creates under the owner, the colour
	 * table and the hover/selection state. An entity without a Feature (a preview shape) may
	 * use the loose shape member instead.
	 *
	 * It is owned by MOON::TopoShapePresentation, not by EcsContext and not by the Feature.
	 * The discretization mesh/entity creation and the picking helpers below are deliberately on
	 * this external side so the feature classes stay independent of rendering and picking. */
	class CTopoShape
	{
	public:
		CTopoShape(::Ecs::Entity p_entity, Core::Engine* p_engine, Ecs::Scene* p_scene);
		~CTopoShape();
		::Ecs::Entity GetEntity() const { return m_entity; }
		Ecs::Scene* GetScene() const { return m_scene; }
		/** The name/tag of the entity, from the scene's row (see Ecs::EntityInfoOps). */
		std::string GetName() const;
		std::string GetTag() const;
		/** The child entity with that name, or a null entity: the render anchors are children of
		 * the entity (AllFaces / AllEdges / AllVertices). */
		::Ecs::Entity ChildOf(const char* p_name) const;
		HighLightOption& getHightLightOption();
		void switchHighLightMode(HighLightOption::Mode mode);
		/** The colour the faces of this shape are drawn with. */
		Maths::FVector4 GetColor() const;
		/** Sets that colour. The material is updated right away unless the render
		 * anchors are not there yet (see ApplyColor). */
		void SetColor(const Maths::FVector4& p_color);
		/** Puts the colour back onto the material. */
		void ApplyColor();
		/** The per-face colour table - one entry per face domain - and the overrides the
		 * hover and the selection put on top of it. Feeds "domainColorTex" of the face
		 * material; the upload is deferred to the next OnUpdate, because allocating it is a
		 * GL call. */
		void SetDomainColors(const std::vector<Maths::FVector4>& p_colors);
		void SetDomainCandidates(const std::vector<int>& p_faceIndices);
		void SetDomainSelectColor(const Maths::FVector4& p_color);
		void SetDomainHoverColor(int p_faceIndex, const Maths::FVector4& p_color);
		void ClearDomainHoverColor();
		void OnUpdate(float p_deltaTime);
		void OnStart();
		/** Checks the feature's shape revision and marks the faces/edges/vertices for a
		 * rebuild when the shape changed since the last sync. Entities without a Feature keep
		 * their loose shape and callers discretize it explicitly (see discretizationShape). */
		void SyncShape();
		void updateChildBuffer();
		std::vector<std::pair<int, int>>GetChildMeshInfo();
		void setChildsMeshTransParent(const std::vector<int>& childs,bool updateBuffer=true);
		/** The shape this handle presents: the Feature's shape when the entity has one, the
		 * loose shape otherwise. */
		Part::TopoShape& GetTopoShape();
		Part::TopoShape GetTopoFace(int childFaceId);
		Part::TopoShape GetTopoEdge(int childFaceId);
		Part::TopoShape GetTopoVertex(int childVertexId);
		void hoverChild(int childId);
		void selectChildFaces(const std::vector<int>&childIds);
		void hoverChildLine(int childId);
		void selectChildLines(const std::vector<int>& childIds);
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
		Part::TopoShapeViewData& D();
		Part::TopoShapeViewData const& D() const;
		void updateChildMesh();
		void updateEdgeMesh();
		void updateVertexMesh();
		void rebuildTopologyTree();
		/** Writes the colour table (defaults + candidates + hover) into the face material. */
		void ApplyDomainColors();
		/** The line segments of one edge of the batched line mesh, in the shape's own space. */
		std::vector<Maths::FVector3> EdgeLineSegments(int p_edgeIndex) const;
		/** The topology group entity (Faces / Edges / Vertices, or Solid_k / Shell_k), made when it
		 * is not there yet. */
		::Ecs::Entity getOrCreateTopoGroup(int shellIndex, const std::string& fallbackName);

		::Ecs::Entity m_entity;
		Core::Engine* m_engine = nullptr;
		Ecs::Scene* m_scene = nullptr;
		/** The shape presented for an entity that has no Feature (a preview / loose shape). */
		Part::TopoShape m_looseShape;
		Part::TopoShapeViewData m_data;
		/// The feature shape revision last discretized; 0 until the first sync.
		std::uint64_t m_presentedRevision = 0;
	};
}
namespace MOON
{
	/** The topology-shape presentation handle of an entity, or nullptr when it has none. */
	Core::ECS::Components::CTopoShape* TopoShapeHandleOf(
		Ecs::Scene& p_scene, ::Ecs::Entity p_entity);
}
