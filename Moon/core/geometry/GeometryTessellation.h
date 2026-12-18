#pragma once
#include <TopoShape.h>

#include <Maths/FVector3.h>
#include <Maths/FVector4.h>
#include <Rendering/Geometry/Vertex.h>

#include <cstdint>
#include <utility>
#include <vector>

namespace MOON::Geometry
{
	/** One face leaf: a non-empty domain of the shape, in face-explorer order. */
	struct FaceLeafData
	{
		int domainIndex = 0;
		int solid = -1;
		int shell = -1;
		int vertexOffset = 0;
		int vertexCount = 0;
		int indexOffset = 0;
		int indexCount = 0;
	};

	/** One edge leaf: a valid polyline in edge order, possibly under several shells. */
	struct EdgeLeafData
	{
		int nameIndex = 0;
		int globalEdgeIndex = 0;
		std::vector<int> shells;
		int vertexOffset = 0;
		int vertexCount = 0;
		int indexOffset = 0;
		int indexCount = 0;
	};

	/** One vertex leaf: a topological vertex, possibly under several shells. */
	struct VertexLeafData
	{
		int vertexIndex = 0;
		std::vector<int> shells;
		int vertexOffset = 0;
		int pointIndex = 0;
	};

	/** Pure CPU result of one tessellation. No scene/entity/mesh pointers in here: the geometry
	 * backend builds it, the editor-side apply step installs it. */
	struct DiscretizationResult
	{
		bool isNull = true;
		/** Source shape for tessellations recorded with a shape result handle (preview/loose
		 * entities): the apply job writes it back onto the entity so selection and loose
		 * shape queries stay in step with the mesh. Empty for plain shape commands. */
		Part::TopoShape sourceShape;
		bool hasSourceShape = false;

		std::vector<int> shellSolid;
		std::vector<std::pair<int, int>> faceSolidShell;
		std::vector<std::vector<int>> edgeShells;
		std::vector<std::vector<int>> vertexShells;

		std::vector<FaceLeafData> faceLeaves;
		std::vector<Maths::FVector4> domainColors;
		std::vector<int> domainIndexToFaceChildIndex;
		std::vector<::Rendering::Geometry::VertexBVH> faceVertices;
		std::vector<uint32_t> faceIndices;

		std::vector<EdgeLeafData> edgeLeaves;
		std::vector<::Rendering::Geometry::VertexBVH> lineVertices;
		std::vector<uint32_t> lineIndices;

		std::vector<VertexLeafData> vertexLeaves;
		std::vector<::Rendering::Geometry::VertexBVH> pointVertices;
		std::vector<uint32_t> pointIndices;
		std::vector<Maths::FVector3> vertexPositions;
	};

	/** Runs the OCCT tessellation of p_shape and collects the pure data model. Must only be
	 * called from the geometry backend thread. */
	DiscretizationResult BuildDiscretization(Part::TopoShape& p_shape, double p_accuracy);
}
