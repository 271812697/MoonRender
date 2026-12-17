#include "core/geometry/GeometryTessellation.h"

#include <Tools.h>

#include <BRep_Tool.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedDataMapOfShapeListOfShape.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopTools_ListIteratorOfListOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Pnt.hxx>

#include <algorithm>
#include <cmath>

namespace MOON::Geometry
{
	namespace
	{
		Maths::FVector3 HsvToRgb(float p_hue, float p_saturation, float p_value)
		{
			const int i = static_cast<int>(p_hue * 6.0f);
			const float f = p_hue * 6.0f - i;
			const float p = p_value * (1.0f - p_saturation);
			const float q = p_value * (1.0f - f * p_saturation);
			const float t = p_value * (1.0f - (1.0f - f) * p_saturation);
			switch (i % 6)
			{
			case 0: return { p_value, t, p };
			case 1: return { q, p_value, p };
			case 2: return { p, p_value, t };
			case 3: return { p, q, p_value };
			case 4: return { t, p, p_value };
			default: return { p_value, p, q };
			}
		}

		// Light per-solid colour: faces outside any solid get a neutral gray, and each solid gets a
		// pastel hue spaced by the golden angle so neighbouring solids stay visually distinct.
		Maths::FVector4 DomainColorForSolid(int p_solidIndex)
		{
			if (p_solidIndex < 0)
			{
				return Maths::FVector4{ 0.85f, 0.85f, 0.88f, 1.0f };
			}
			if (p_solidIndex == 0)
			{
				return Maths::FVector4{ 1.0f, 1.0f, 1.0f, 1.0f };
			}
			const float hue = std::fmod(p_solidIndex * 137.508f, 360.0f) / 360.0f;
			const auto rgb = HsvToRgb(hue, 0.38f, 0.95f);
			return Maths::FVector4{ rgb.x, rgb.y, rgb.z, 1.0f };
		}

		/** Fills shellSolid/faceSolidShell/edgeShells/vertexShells from the shape's topology. */
		void BuildTopology(const TopoDS_Shape& p_shape, DiscretizationResult& p_result)
		{
			TopTools_IndexedMapOfShape solidMap;
			TopTools_IndexedMapOfShape shellMap;
			for (TopExp_Explorer ex(p_shape, TopAbs_SOLID); ex.More(); ex.Next())
			{
				solidMap.Add(ex.Current());
			}
			for (TopExp_Explorer ex(p_shape, TopAbs_SHELL); ex.More(); ex.Next())
			{
				shellMap.Add(ex.Current());
			}

			TopTools_IndexedDataMapOfShapeListOfShape shell2Solid;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_SHELL, TopAbs_SOLID, shell2Solid);
			p_result.shellSolid.assign(shellMap.Extent(), -1);
			for (int i = 1; i <= shellMap.Extent(); ++i)
			{
				const TopoDS_Shape& shell = shellMap(i);
				if (shell2Solid.Contains(shell))
				{
					const auto& solids = shell2Solid.FindFromKey(shell);
					if (!solids.IsEmpty())
					{
						p_result.shellSolid[i - 1] = solidMap.FindIndex(solids.First()) - 1;
					}
				}
			}

			TopTools_IndexedDataMapOfShapeListOfShape face2Solid;
			TopTools_IndexedDataMapOfShapeListOfShape face2Shell;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_FACE, TopAbs_SOLID, face2Solid);
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_FACE, TopAbs_SHELL, face2Shell);
			for (TopExp_Explorer ex(p_shape, TopAbs_FACE); ex.More(); ex.Next())
			{
				const TopoDS_Shape& face = ex.Current();
				int solidIdx = -1;
				int shellIdx = -1;
				if (face2Solid.Contains(face))
				{
					const auto& solids = face2Solid.FindFromKey(face);
					if (!solids.IsEmpty())
					{
						solidIdx = solidMap.FindIndex(solids.First()) - 1;
					}
				}
				if (face2Shell.Contains(face))
				{
					const auto& shells = face2Shell.FindFromKey(face);
					if (!shells.IsEmpty())
					{
						shellIdx = shellMap.FindIndex(shells.First()) - 1;
					}
				}
				p_result.faceSolidShell.emplace_back(solidIdx, shellIdx);
			}

			TopTools_IndexedMapOfShape edgeMap;
			TopExp::MapShapes(p_shape, TopAbs_EDGE, edgeMap);
			TopTools_IndexedDataMapOfShapeListOfShape edge2Shell;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_EDGE, TopAbs_SHELL, edge2Shell);
			for (int i = 1; i <= edgeMap.Extent(); ++i)
			{
				const TopoDS_Shape& edge = edgeMap(i);
				std::vector<int> shells;
				if (edge2Shell.Contains(edge))
				{
					const auto& shellsOfEdge = edge2Shell.FindFromKey(edge);
					for (TopTools_ListIteratorOfListOfShape it(shellsOfEdge); it.More(); it.Next())
					{
						const int shellIdx = shellMap.FindIndex(it.Value()) - 1;
						if (std::find(shells.begin(), shells.end(), shellIdx) == shells.end())
						{
							shells.push_back(shellIdx);
						}
					}
				}
				p_result.edgeShells.push_back(std::move(shells));
			}

			TopTools_IndexedMapOfShape vertexMap;
			TopExp::MapShapes(p_shape, TopAbs_VERTEX, vertexMap);
			TopTools_IndexedDataMapOfShapeListOfShape vertex2Shell;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_VERTEX, TopAbs_SHELL, vertex2Shell);
			for (int i = 1; i <= vertexMap.Extent(); ++i)
			{
				const TopoDS_Shape& vertex = vertexMap(i);
				std::vector<int> shells;
				if (vertex2Shell.Contains(vertex))
				{
					const auto& shellsOfVertex = vertex2Shell.FindFromKey(vertex);
					for (TopTools_ListIteratorOfListOfShape it(shellsOfVertex); it.More(); it.Next())
					{
						const int shellIdx = shellMap.FindIndex(it.Value()) - 1;
						if (std::find(shells.begin(), shells.end(), shellIdx) == shells.end())
						{
							shells.push_back(shellIdx);
						}
					}
				}
				p_result.vertexShells.push_back(std::move(shells));
			}
		}

		/** Tessellates the faces, builds the batched face vertex/index arrays. */
		void BuildFaces(Part::TopoShape& p_shape, double p_accuracy, DiscretizationResult& p_result)
		{
			std::vector<Data::ComplexGeoData::Domain> domains;
			p_shape.getDomainfaces(domains, p_accuracy);
			p_result.domainIndexToFaceChildIndex.assign(domains.size(), -1);
			p_result.faceLeaves.clear();
			p_result.domainColors.clear();
			p_result.faceVertices.clear();
			p_result.faceIndices.clear();

			int vertexOffset = 0;
			int indexOffset = 0;
			for (int i = 0; i < static_cast<int>(domains.size()); ++i)
			{
				const auto& domain = domains[i];
				if (domain.facets.empty())
				{
					continue;
				}
				const int leafOrdinal = static_cast<int>(p_result.faceLeaves.size());
				const std::pair<int, int> solidShell
					= i < static_cast<int>(p_result.faceSolidShell.size())
					? p_result.faceSolidShell[i]
					: std::make_pair(-1, -1);

				FaceLeafData leaf;
				leaf.domainIndex = i;
				leaf.solid = solidShell.first;
				leaf.shell = solidShell.second;
				leaf.vertexOffset = vertexOffset;
				leaf.vertexCount = static_cast<int>(domain.points.size());
				leaf.indexOffset = indexOffset;
				leaf.indexCount = static_cast<int>(domain.facets.size()) * 3;
				p_result.faceLeaves.push_back(leaf);
				p_result.domainIndexToFaceChildIndex[i] = leafOrdinal;
				p_result.domainColors.push_back(DomainColorForSolid(solidShell.first));

				// domainId.y is the face leaf's picking id; it is patched when the job installs
				// the leaf entities. domainId.x is the domain ordinal the shader maps
				// back to the per-domain colour table.
				const Maths::FVector2 domainId{ static_cast<float>(leafOrdinal), 0.0f };
				for (size_t k = 0; k < domain.points.size(); ++k)
				{
					const auto& point = domain.points[k];
					const auto& uv = domain.uvs[k];
					const auto& normal = domain.normals[k];
					::Rendering::Geometry::VertexBVH vertex;
					vertex.position = Maths::FVector3{
						static_cast<float>(point.x), static_cast<float>(point.y),
						static_cast<float>(point.z) };
					vertex.texCoords = Maths::FVector2{
						static_cast<float>(uv.x), static_cast<float>(uv.y) };
					vertex.normals = Maths::FVector3{
						static_cast<float>(normal.x), static_cast<float>(normal.y),
						static_cast<float>(normal.z) };
					vertex.domainId = domainId;
					p_result.faceVertices.push_back(vertex);
				}
				for (const auto& facet : domain.facets)
				{
					p_result.faceIndices.push_back(
						static_cast<uint32_t>(leaf.vertexOffset + facet.I1));
					p_result.faceIndices.push_back(
						static_cast<uint32_t>(leaf.vertexOffset + facet.I2));
					p_result.faceIndices.push_back(
						static_cast<uint32_t>(leaf.vertexOffset + facet.I3));
				}
				vertexOffset += leaf.vertexCount;
				indexOffset += leaf.indexCount;
			}
		}

		/** Extracts the edge polylines and builds the batched line mesh arrays. */
		void BuildEdges(const TopoDS_Shape& p_shape, DiscretizationResult& p_result)
		{
			p_result.edgeLeaves.clear();
			p_result.lineVertices.clear();
			p_result.lineIndices.clear();
			if (p_shape.IsNull())
			{
				return;
			}

			TopTools_IndexedDataMapOfShapeListOfShape edge2Face;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_EDGE, TopAbs_FACE, edge2Face);
			TopTools_IndexedMapOfShape edgeMap;
			TopExp::MapShapes(p_shape, TopAbs_EDGE, edgeMap);

			for (int i = 1; i <= edgeMap.Extent(); ++i)
			{
				const TopoDS_Edge& edge = TopoDS::Edge(edgeMap(i));
				std::vector<gp_Pnt> points;
				bool valid = Part::Tools::getPolygon3D(edge, points);
				if (!valid)
				{
					const int faceIndex = edge2Face.FindIndex(edge);
					if (faceIndex >= 1)
					{
						const auto& faces = edge2Face.FindFromIndex(faceIndex);
						if (!faces.IsEmpty())
						{
							const TopoDS_Face& face = TopoDS::Face(faces.First());
							valid = Part::Tools::getPolygonOnTriangulation(edge, face, points);
						}
					}
				}
				if (!valid || points.empty())
				{
					continue;
				}

				const int validOrdinal = static_cast<int>(p_result.edgeLeaves.size());
				EdgeLeafData leaf;
				leaf.nameIndex = validOrdinal;
				leaf.globalEdgeIndex = i - 1;
				if (leaf.globalEdgeIndex < static_cast<int>(p_result.edgeShells.size()))
				{
					leaf.shells = p_result.edgeShells[leaf.globalEdgeIndex];
				}
				leaf.vertexOffset = static_cast<int>(p_result.lineVertices.size());
				leaf.vertexCount = static_cast<int>(points.size());
				leaf.indexOffset = static_cast<int>(p_result.lineIndices.size());
				leaf.indexCount = std::max(0, (static_cast<int>(points.size()) - 1) * 2);

				const int base = leaf.vertexOffset;
				for (int k = 0; k < static_cast<int>(points.size()); ++k)
				{
					const gp_Pnt& point = points[k];
					::Rendering::Geometry::VertexBVH vertex;
					vertex.position = Maths::FVector3{
						static_cast<float>(point.X()), static_cast<float>(point.Y()),
						static_cast<float>(point.Z()) };
					// domainId.y is the first leaf's picking id, patched when the job installs.
					vertex.domainId = { static_cast<float>(validOrdinal), 0.0f };
					p_result.lineVertices.push_back(vertex);
				}
				for (int k = 0; k + 1 < static_cast<int>(points.size()); ++k)
				{
					p_result.lineIndices.push_back(static_cast<uint32_t>(base + k));
					p_result.lineIndices.push_back(static_cast<uint32_t>(base + k + 1));
				}
				p_result.edgeLeaves.push_back(std::move(leaf));
			}
		}

		/** Builds the point batch of the shape's topological vertices. */
		void BuildVertices(const TopoDS_Shape& p_shape, DiscretizationResult& p_result)
		{
			p_result.vertexLeaves.clear();
			p_result.pointVertices.clear();
			p_result.pointIndices.clear();
			p_result.vertexPositions.clear();
			if (p_shape.IsNull())
			{
				return;
			}

			TopTools_IndexedMapOfShape vertexMap;
			TopExp::MapShapes(p_shape, TopAbs_VERTEX, vertexMap);
			for (int i = 1; i <= vertexMap.Extent(); ++i)
			{
				const gp_Pnt point = BRep_Tool::Pnt(TopoDS::Vertex(vertexMap(i)));
				const Maths::FVector3 position{
					static_cast<float>(point.X()), static_cast<float>(point.Y()),
					static_cast<float>(point.Z()) };

				VertexLeafData leaf;
				leaf.vertexIndex = i - 1;
				if (i - 1 < static_cast<int>(p_result.vertexShells.size()))
				{
					leaf.shells = p_result.vertexShells[i - 1];
				}
				leaf.pointIndex = static_cast<int>(p_result.pointIndices.size());
				leaf.vertexOffset = leaf.pointIndex;

				::Rendering::Geometry::VertexBVH vertex;
				vertex.position = position;
				vertex.texCoords = { static_cast<float>(i - 1), 0.0f };
				// domainId.y is the first leaf's picking id, patched when the job installs.
				vertex.domainId = { static_cast<float>(i - 1), 0.0f };
				p_result.pointVertices.push_back(vertex);
				p_result.pointIndices.push_back(static_cast<uint32_t>(leaf.pointIndex));
				p_result.vertexPositions.push_back(position);
				p_result.vertexLeaves.push_back(std::move(leaf));
			}
		}
	}

	DiscretizationResult BuildDiscretization(Part::TopoShape& p_shape, double p_accuracy)
	{
		DiscretizationResult result;
		if (p_shape.isNull() || p_shape.getShape().IsNull())
		{
			return result;
		}
		result.isNull = false;
		const TopoDS_Shape shape = p_shape.getShape();
		BuildTopology(shape, result);
		// Faces first: getDomainfaces() cleans and re-tessellates the shape, so the edge
		// polygons below must see the triangulation it produced - the same order the old
		// CTopoShape::OnUpdate used.
		BuildFaces(p_shape, p_accuracy, result);
		BuildEdges(shape, result);
		BuildVertices(shape, result);
		return result;
	}
}
