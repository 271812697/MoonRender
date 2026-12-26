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
	/** The presentation/picking view of one entity's topology shape.
	 *
	 * The authoritative Part::TopoShape lives in MOON::CTopoShape, in the ECS
	 * MOON::TopoShapeManager row of this entity. A feature result, an imported shape, a direct
	 * modelling result and a preview are all just rows of that manager. This class owns only
	 * what is derived from the row for display: batched meshes, the topology child entities,
	 * colours, picking maps and hover/selection state.
	 *
	 * It is owned by MOON::TopoShapePresentation; neither the view nor the feature owns a
	 * committed shape. */
	class TopoShapeView
	{
	public:
		TopoShapeView(::Ecs::Entity p_entity, Core::Engine* p_engine, Ecs::Scene* p_scene);
		~TopoShapeView();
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
		/** Checks the entity's CTopoShape revision and rebuilds faces/edges/vertices when the
		 * manager has committed a new shape since the last sync. Returns true when it rebuilt. */
		bool SyncShape();
		void updateChildBuffer();
		std::vector<std::pair<int, int>>GetChildMeshInfo();
		void setChildsMeshTransParent(const std::vector<int>& childs,bool updateBuffer=true);
		/** The committed shape in this entity's MOON::TopoShapeManager row. Returns an empty
		 * shape while the row is absent; the view may render before a shape has been committed. */
		Part::TopoShape const& GetTopoShape() const;
		Part::TopoShape GetTopoFace(int childFaceId);
		Part::TopoShape GetTopoEdge(int childFaceId);
		Part::TopoShape GetTopoVertex(int childVertexId);
		/** Edge for a discretized edge child index (the suffix of an "Edge_<i>" leaf),
		 * mapped through edgeRawToChildIndex. Unlike GetTopoEdge (raw TopExp index),
		 * this resolves the skipped-empty-edge case correctly. */
		Part::TopoShape GetTopoEdgeByChildIndex(int p_childIndex);
		void hoverChild(int childId);
		void selectChildFaces(const std::vector<int>&childIds);
		void hoverChildLine(int childId);
		void selectChildLines(const std::vector<int>& childIds);
		void hoverChildVertex(int childId);
		void selectChildVertex(const std::vector<int>&childIds);
		/** The discretized batch of one topological sub-shape, in the shape's local space.
		 * A face's indices form triangles, an edge's indices form line pairs and a vertex
		 * has one point (its indices vector is {0}). Empty sub-shapes that discretization
		 * skipped return false; their index is not assumed to match a mesh child index. */
		struct SubShapeMesh
		{
			std::vector<Eigen::Vector3f> vertices;
			std::vector<std::uint32_t> indices;
		};
		/** p_subShapeIndex is 1-based in the per-type TopExp::MapShapes enumeration, the
		 * same numbering as GetTopoFace / GetTopoEdge / GetTopoVertex. Use the
		 * TopoDS_Shape overload when starting from the full-shape MapShapes index. */
		bool GetSubShapeMesh(
			TopAbs_ShapeEnum p_type,
			int p_subShapeIndex,
			SubShapeMesh& p_out) const;
		bool GetSubShapeMesh(
			const TopoDS_Shape& p_subShape,
			SubShapeMesh& p_out) const;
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
		Part::TopoShapeViewData m_data;
		/// The CTopoShape revision last discretized; 0 until the first sync.
		std::uint64_t m_presentedRevision = 0;
	};
}
namespace MOON
{
	/** The topology-shape presentation view of an entity, or nullptr when it has none. */
	Core::ECS::Components::TopoShapeView* TopoShapeHandleOf(
		Ecs::Scene& p_scene, ::Ecs::Entity p_entity);
}
