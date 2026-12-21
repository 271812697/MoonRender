#include "toolInterface/GeneratedMeshPresentation.h"

#include "GmshMesher.h"
#include "core/log.h"
#include "editor/UI/TreeViewPanel/treesync.h"

#include <Core/Engine.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/ResourceManagement/MaterialManager.h>
#include <Core/Resources/MaterialAsset.h>
#include <Ecs/MaterialOps.h>
#include <Ecs/RenderableOps.h>
#include <Ecs/Scene.h>
#include <Rendering/Data/MaterialInstance.h>
#include <Rendering/Geometry/Vertex.h>
#include <Rendering/Resources/Mesh.h>
#include <Rendering/Resources/Model.h>
#include <Rendering/Settings/EPrimitiveMode.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace MOON::GeneratedMeshPresentation
{
	namespace
	{
		using Rendering::Geometry::Vertex;
		using Rendering::Geometry::VertexBVH;
		using Rendering::Resources::Model;
		using Rendering::Settings::EPrimitiveMode;

		constexpr float kVolumeWireColor[3] = { 0.28f, 0.84f, 0.96f };
		constexpr float kSurfaceAlbedo[4] = { 0.24f, 0.56f, 0.86f, 1.0f };
		constexpr float kSurfaceWireColor[3] = { 0.95f, 0.79f, 0.36f };
		constexpr float kCurveColor[3] = { 0.45f, 0.92f, 0.58f };

		const double* Node(const std::vector<double>& p_coordinates, std::uint32_t p_index)
		{
			return p_coordinates.data() + static_cast<std::size_t>(p_index) * 3;
		}

		std::vector<VertexBVH> MakeLineVertices(const std::vector<double>& p_coordinates)
		{
			std::vector<VertexBVH> vertices;
			vertices.reserve(p_coordinates.size() / 3);
			for (std::size_t i = 0; i + 2 < p_coordinates.size(); i += 3) {
				VertexBVH vertex{};
				vertex.position = Maths::FVector3{
					static_cast<float>(p_coordinates[i]),
					static_cast<float>(p_coordinates[i + 1]),
					static_cast<float>(p_coordinates[i + 2])
				};
				vertex.texCoords = Maths::FVector2{ 0.0f, 0.0f };
				vertex.normals = Maths::FVector3{ 0.0f, 0.0f, 0.0f };
				vertex.domainId = Maths::FVector2{ 0.0f, 0.0f };
				vertices.push_back(vertex);
			}
			return vertices;
		}

		Rendering::Resources::Mesh* MakeLineMesh(
			const std::vector<double>& p_coordinates,
			const std::vector<std::uint32_t>& p_indices,
			std::uint32_t p_materialIndex)
		{
			const std::vector<VertexBVH> vertices = MakeLineVertices(p_coordinates);
			auto* mesh = new Rendering::Resources::Mesh(
				vertices, p_indices, p_materialIndex, EPrimitiveMode::LINES);
			// The VertexBVH constructor of Mesh does not compute bounds itself (the Vertex
			// constructor does); the line passes need them.
			mesh->ComputeBoundingSphereAndBox();
			return mesh;
		}

		Core::Resources::MaterialAsset* LoadMaterial(const char* p_path)
		{
			auto* asset = ::Core::Global::ServiceLocator::Get<
				Core::ResourceManagement::MaterialManager>().GetResource(p_path, true);
			if (asset == nullptr || !asset->HasMaterial()) {
				CORE_WARN("[Mesh] material asset {} is missing", p_path);
				return nullptr;
			}
			return asset;
		}

		std::unique_ptr<Rendering::Data::MaterialInstance> MakeSurfaceMaterial()
		{
			Core::Resources::MaterialAsset* asset = LoadMaterial(":Materials/Default.mat");
			if (asset == nullptr) {
				return nullptr;
			}
			auto instance = asset->CreateInstance();
			if (!instance) {
				return nullptr;
			}
			const Maths::FVector4 albedo{
				kSurfaceAlbedo[0], kSurfaceAlbedo[1], kSurfaceAlbedo[2], kSurfaceAlbedo[3]
			};
			instance->SetProperty("u_Albedo", albedo);
			instance->TrySetProperty("u_Roughness", 0.8f);
			instance->TrySetProperty("u_Metallic", 0.0f);
			instance->SetBackfaceCulling(false);
			// The wireframe lines are coplanar with the triangles: push the triangles back a
			// little, the same polygon offset the CAD face material uses for its edge overlay.
			instance->SetPolygonOffsetFill(true);
			instance->SetCastShadows(false);
			instance->SetReceiveShadows(false);
			return instance;
		}

		std::unique_ptr<Rendering::Data::MaterialInstance> MakeLineMaterial(
			const float p_color[3],
			float p_width)
		{
			Core::Resources::MaterialAsset* asset = LoadMaterial(":Materials/CADLine.mat");
			if (asset == nullptr) {
				return nullptr;
			}
			auto instance = asset->CreateInstance();
			if (!instance) {
				return nullptr;
			}
			instance->TrySetProperty(
				"color", Maths::FVector3{ p_color[0], p_color[1], p_color[2] });
			instance->SetLineWidth(p_width);
			return instance;
		}

		::Ecs::Entity CreateEntity(
			::Core::Engine& p_engine,
			Ecs::Scene& p_scene,
			const std::string& p_name,
			const char* p_tag)
		{
			const ::Ecs::Entity entity = p_engine.CreateEntity(p_name, p_tag);
			if (!entity.isNull()) {
				p_scene.AddEntity(entity);
			}
			return entity;
		}

		Model* AttachEmptyModel(Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
		{
			auto* model = new Model("GmshDisplayModel_" + std::to_string(p_entity.getId()));
			Ecs::SetModel(p_scene, p_entity, model);
			return model;
		}

		/// Adds triangle render vertices with flat per-triangle normals. Gmsh lists the three
		/// corner nodes first for both the 3-node and the 6-node triangle. The edges of the
		/// triangle become the wireframe line indices while we are here.
		bool BuildTriangleSoup(
			const std::vector<double>& p_coordinates,
			const std::vector<std::uint32_t>& p_connectivity,
			std::size_t p_nodesPerTriangle,
			std::vector<Vertex>& p_vertices,
			std::vector<std::uint32_t>& p_triangleIndices,
			std::vector<std::uint32_t>& p_wireIndices)
		{
			if (p_nodesPerTriangle < 3 || p_connectivity.size() % p_nodesPerTriangle != 0) {
				return false;
			}
			const std::size_t triangleCount = p_connectivity.size() / p_nodesPerTriangle;
			p_vertices.reserve(triangleCount * 3);
			p_triangleIndices.reserve(triangleCount * 3);
			p_wireIndices.reserve(triangleCount * 6);

			for (std::size_t i = 0; i < triangleCount; ++i) {
				const std::uint32_t* corners = &p_connectivity[i * p_nodesPerTriangle];
				const double* a = Node(p_coordinates, corners[0]);
				const double* b = Node(p_coordinates, corners[1]);
				const double* c = Node(p_coordinates, corners[2]);
				const double abx = b[0] - a[0], aby = b[1] - a[1], abz = b[2] - a[2];
				const double acx = c[0] - a[0], acy = c[1] - a[1], acz = c[2] - a[2];
				const double nx = aby * acz - abz * acy;
				const double ny = abz * acx - abx * acz;
				const double nz = abx * acy - aby * acx;
				const double length = std::sqrt(nx * nx + ny * ny + nz * nz);

				p_wireIndices.push_back(corners[0]);
				p_wireIndices.push_back(corners[1]);
				p_wireIndices.push_back(corners[1]);
				p_wireIndices.push_back(corners[2]);
				p_wireIndices.push_back(corners[2]);
				p_wireIndices.push_back(corners[0]);

				if (!(length > 1.0e-20)) {
					continue;
				}
				const double normal[3] = { nx / length, ny / length, nz / length };
				const double* points[3] = { a, b, c };
				for (const double* point : points) {
					Vertex vertex{};
					for (int k = 0; k < 3; ++k) {
						vertex.position[k] = static_cast<float>(point[k]);
						vertex.normals[k] = static_cast<float>(normal[k]);
					}
					vertex.texCoords[0] = 0.0f;
					vertex.texCoords[1] = 0.0f;
					vertex.tangent[0] = 1.0f;
					vertex.tangent[1] = 0.0f;
					vertex.tangent[2] = 0.0f;
					vertex.bitangent[0] = 0.0f;
					vertex.bitangent[1] = 1.0f;
					vertex.bitangent[2] = 0.0f;
					p_triangleIndices.push_back(static_cast<std::uint32_t>(p_vertices.size()));
					p_vertices.push_back(vertex);
				}
			}
			return !p_triangleIndices.empty();
		}
	}

	bool IsMeshEntityTag(const std::string& p_tag)
	{
		return p_tag == kVolumeTag || p_tag == kSurfaceTag || p_tag == kCurveTag;
	}

	::Ecs::Entity CreateVolumeEntity(
		::Core::Engine& p_engine,
		Ecs::Scene& p_scene,
		const std::string& p_name,
		const Mesh::GmshMeshResult& p_mesh)
	{
		const Mesh::TetrahedralMesh& mesh = p_mesh.mesh;
		if (!p_mesh.success || mesh.connectivity.empty() || mesh.nodeCoordinates.size() < 9) {
			return {};
		}
		const std::size_t nodesPerTetrahedron = mesh.nodesPerTetrahedron();
		if (nodesPerTetrahedron < 4) {
			return {};
		}

		// Volume display: every unique tetrahedral edge as a line mesh. Interior edges stay
		// visible because there is no opaque shell in front of them.
		std::unordered_set<std::uint64_t> seenEdges;
		std::vector<std::uint32_t> edgeIndices;
		const std::size_t tetrahedronCount = mesh.tetrahedronCount();
		edgeIndices.reserve(tetrahedronCount * 12);
		seenEdges.reserve(tetrahedronCount * 3);
		for (std::size_t i = 0; i < tetrahedronCount; ++i) {
			const std::uint32_t* corners = &mesh.connectivity[i * nodesPerTetrahedron];
			for (int first = 0; first < 4; ++first) {
				for (int second = first + 1; second < 4; ++second) {
					std::uint32_t a = corners[first];
					std::uint32_t b = corners[second];
					if (a > b) {
						std::swap(a, b);
					}
					const std::uint64_t key =
						(static_cast<std::uint64_t>(a) << 32) | static_cast<std::uint64_t>(b);
					if (seenEdges.insert(key).second) {
						edgeIndices.push_back(a);
						edgeIndices.push_back(b);
					}
				}
			}
		}
		if (edgeIndices.empty()) {
			return {};
		}

		auto lineMaterial = MakeLineMaterial(kVolumeWireColor, 1.15f);
		if (!lineMaterial) {
			return {};
		}

		const ::Ecs::Entity entity = CreateEntity(p_engine, p_scene, p_name, kVolumeTag);
		if (entity.isNull()) {
			return {};
		}
		Model* model = AttachEmptyModel(p_scene, entity);
		model->AddMesh(MakeLineMesh(mesh.nodeCoordinates, edgeIndices, 0));
		model->computeBoxAndShpere();
		Ecs::SetMaterialInstanceAtIndex(p_scene, entity, 0, std::move(lineMaterial));
		GetTreeViewSync.Add(entity);
		CORE_INFO("[Mesh] scene entity '{}' (volume wireframe, {} unique edges)", p_name, edgeIndices.size() / 2);
		return entity;
	}

	::Ecs::Entity CreateSurfaceEntity(
		::Core::Engine& p_engine,
		Ecs::Scene& p_scene,
		const std::string& p_name,
		const Mesh::GmshSurfaceMeshResult& p_mesh)
	{
		const Mesh::GmshSurfaceMesh& mesh = p_mesh.mesh;
		if (!p_mesh.success || mesh.connectivity.empty() || mesh.nodeCoordinates.size() < 9) {
			return {};
		}

		std::vector<Vertex> vertices;
		std::vector<std::uint32_t> triangleIndices;
		std::vector<std::uint32_t> wireIndices;
		if (!BuildTriangleSoup(
				mesh.nodeCoordinates,
				mesh.connectivity,
				mesh.nodesPerTriangle(),
				vertices,
				triangleIndices,
				wireIndices)) {
			return {};
		}

		auto surfaceMaterial = MakeSurfaceMaterial();
		auto wireMaterial = MakeLineMaterial(kSurfaceWireColor, 1.2f);
		if (!surfaceMaterial || !wireMaterial) {
			return {};
		}

		const ::Ecs::Entity entity = CreateEntity(p_engine, p_scene, p_name, kSurfaceTag);
		if (entity.isNull()) {
			return {};
		}
		Model* model = AttachEmptyModel(p_scene, entity);
		// Material slot 0: the shaded triangles.
		model->AddMesh(new Rendering::Resources::Mesh(
			vertices, triangleIndices, 0, EPrimitiveMode::TRIANGLES));
		// Material slot 1: the triangle edge wireframe.
		if (!wireIndices.empty()) {
			model->AddMesh(MakeLineMesh(mesh.nodeCoordinates, wireIndices, 1));
		}
		model->computeBoxAndShpere();
		Ecs::SetMaterialInstanceAtIndex(p_scene, entity, 0, std::move(surfaceMaterial));
		Ecs::SetMaterialInstanceAtIndex(p_scene, entity, 1, std::move(wireMaterial));
		GetTreeViewSync.Add(entity);
		CORE_INFO("[Mesh] scene entity '{}' (surface, {} triangles)", p_name, mesh.triangleCount());
		return entity;
	}

	::Ecs::Entity CreateCurveEntity(
		::Core::Engine& p_engine,
		Ecs::Scene& p_scene,
		const std::string& p_name,
		const Mesh::GmshCurveMeshResult& p_mesh)
	{
		const Mesh::GmshCurveMesh& mesh = p_mesh.mesh;
		const std::size_t nodesPerSegment = mesh.nodesPerSegment();
		if (!p_mesh.success || mesh.connectivity.empty() || nodesPerSegment < 2
			|| mesh.nodeCoordinates.size() < 6) {
			return {};
		}

		std::vector<std::uint32_t> lineIndices;
		lineIndices.reserve(mesh.segmentCount() * 2);
		for (std::size_t i = 0; i < mesh.segmentCount(); ++i) {
			const std::uint32_t* ends = &mesh.connectivity[i * nodesPerSegment];
			lineIndices.push_back(ends[0]);
			lineIndices.push_back(ends[1]);
		}
		if (lineIndices.empty()) {
			return {};
		}

		auto lineMaterial = MakeLineMaterial(kCurveColor, 2.0f);
		if (!lineMaterial) {
			return {};
		}

		const ::Ecs::Entity entity = CreateEntity(p_engine, p_scene, p_name, kCurveTag);
		if (entity.isNull()) {
			return {};
		}
		Model* model = AttachEmptyModel(p_scene, entity);
		model->AddMesh(MakeLineMesh(mesh.nodeCoordinates, lineIndices, 0));
		model->computeBoxAndShpere();
		Ecs::SetMaterialInstanceAtIndex(p_scene, entity, 0, std::move(lineMaterial));
		GetTreeViewSync.Add(entity);
		CORE_INFO("[Mesh] scene entity '{}' (line, {} segments)", p_name, mesh.segmentCount());
		return entity;
	}

	void DestroyMeshModel(Ecs::Scene& p_scene, ::Ecs::Entity p_entity)
	{
		if (Model* model = Ecs::ModelOf(p_scene, p_entity)) {
			Ecs::SetModel(p_scene, p_entity, nullptr);
			delete model;
		}
	}
}
