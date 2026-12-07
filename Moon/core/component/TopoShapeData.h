#pragma once

// The state of one topology shape, owned by Part::TopoShapeManager (see TopoShapeManager.h).
//
// It used to be `CTopoShapeInternal`, a pimpl inside the component. The component is a handle
// now: while it is attached to a scene the state lives in the manager's row, and while it is
// not, the component keeps a copy in its staging member - exactly the shape Core::ECS::CCamera
// and the other ECS-backed components have.
//
// This header is where the type has to live because the component declares the staging member
// by value (well, by unique_ptr); the behaviour that works on this data stays on CTopoShape.

#include <Ecs/Entity.h>               // ::Ecs::Entity (the topology leaves are entities)
#include <Rendering/Resources/Mesh.h> // Rendering::Resources::Mesh

#include <Maths/FVector3.h>
#include <Maths/FVector4.h>

#include "TopoShape.h"

#include <Eigen/Dense>

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace Core::ECS::Components
{
	/** How a picked face is shown: recoloured, or made transparent. It is part of the shape's
	 * data because it outlives a selection (see the inspection panel). */
	struct HighLightOption
	{
		enum Mode
		{
			Color = 0,
			Transparent = 1
		};
		Mode mode{ Color };
		Maths::FVector4 hoverColor = { 1,0.706,0,1 };
		Maths::FVector4 selectColor = { 1,0.510,0,1 };
	};
}

namespace Part
{
	/** Everything a topology shape carries between two discretizations. */
	struct TopoShapeData
	{
		Core::ECS::Components::HighLightOption highOption;
		/** What GetColor() answers while there is no material to read the colour back from;
		 * SetColor() keeps it up to date (see CTopoShape::ApplyColor). The default used to be
		 * FilamentPBR's #b8b8b8 (Qt-Filament's MaterialPreview default), which reads as a mid
		 * grey under the viewport's rig, and then plain white, which reads as a warm-neutral
		 * light grey - both miss the cool cast a CAD body has in the reference viewports.
		 * #DAE2EE (a light grey a touch towards blue, B - R = +20) is what lands on their lit
		 * faces (~#A4ADB8) under the same rig. */
		Maths::FVector4 color{ 0.855f, 0.886f, 0.933f, 1.0f };
		Part::TopoShape mTopoShape;
		std::vector<std::pair<int, int>> childMeshInfos;
		/*
		Topology tree:
		- faceActors / edgeActors keep the entities of the leaves created during
		  discretization (stage C of docs/FeatureRebuild.md: the row names entities,
		  not editor objects). They used to live directly under the "Face"/"Edge"
		  render children; now they are parented under Solid/Shell groups.
		- faceSolidShell / edgeShell map each face/edge to its ancestor
		  solid/shell indices so leaves can be grouped topologically.
		- shellGroups / topoGroupList track the group entities for cleanup.
		*/
		std::vector<::Ecs::Entity> faceActors;
		std::vector<::Ecs::Entity> edgeActors;
		std::vector<::Ecs::Entity> vertexActors;
		std::vector<std::pair<int, int>> faceSolidShell;
		std::vector<int> shellSolid;
		// All ancestor shells per global edge index. An edge shared by several
		// shells (e.g. the boundary between two solids) gets one leaf actor per
		// shell so the TreeView shows the real topology.
		std::vector<std::vector<int>> edgeShells;
		// The same for vertices: one leaf actor per owning shell, and the range of
		// the point mesh each vertex occupies (a vertex is one point, so the range
		// is one index - kept as a range so the visibility filtering reads like the
		// edge one).
		std::vector<std::vector<::Ecs::Entity>> vertexLeafActors;
		std::vector<std::pair<int, int>> vertexIndexRanges;
		std::vector<std::vector<int>> vertexShells;
		/** Where each vertex sits, in the shape's own coordinates: what the hover
		 * and the selection of a vertex draw their marker at. */
		std::vector<Maths::FVector3> vertexPositions;
		std::map<int, ::Ecs::Entity> shellGroups;
		std::map<int, ::Ecs::Entity> solidGroups;
		std::map<std::string, ::Ecs::Entity> fallbackGroups;
		std::vector<::Ecs::Entity> topoGroupList;
		// Edge visibility: the line mesh keeps one index range per valid edge;
		// updateEdgeMesh re-uploads only the indices of edges whose leaf actors
		// are active (IsActive already accounts for inactive ancestors).
		::Rendering::Resources::Mesh* lineMesh = nullptr;
		/** The batched vertices of the shape: one point per topological vertex, on
		 * the "AllVertices" render child of the actor (see updateVertex). */
		::Rendering::Resources::Mesh* vertexMesh = nullptr;
		std::vector<std::pair<int, int>> edgeIndexRanges;
		std::vector<std::vector<::Ecs::Entity>> edgeLeafActors;
		/*
		use these two vectors because we may skip some empty domains
		 when we generate childMeshInfos
		*/
		std::vector<int> domainIndexToFaceChildIndex;
		//std::vector<int>domainIndexToEdgeChildIndex;
		bool updateFace = false;
		bool updateEdge = false;
		bool updateVertex = false;
		bool updateChildMesh = false;
		bool hoverLine = false;
		bool hoverVertex = false;
		int hoverVertexId = -1;
		std::vector<int> selectedVertexIds;
		std::vector<int> curOpaqueChildMeshIndex;
		std::vector<int> curTransparentChildMeshIndex;
		std::vector<std::pair<int, int>> curTransparentChildMesh;
		std::vector<std::pair<int, int>> curOpaqueChildMesh;
		std::vector<Eigen::Vector3f> hoverLineSeg;
		std::vector<std::vector<Eigen::Vector3f>> selectLineSeg;
		// The face colour table and the overrides the hover/selection put on it (see
		// CTopoShape::SetDomainColors). They used to be a CBatchMeshTriangle on the
		// "AllFaces" child.
		std::vector<Maths::FVector4> domainColors;
		std::vector<int> domainCandidates;
		Maths::FVector4 domainCandidateColor{ 1.0f, 0.510f, 0.0f, 1.0f };
		int domainHoverIndex = -1;
		Maths::FVector4 domainHoverColor{ 1.0f, 0.706f, 0.0f, 1.0f };
		bool domainColorsDirty = false;
	};
}
