#include "core/FeatureEntity.h"

#include "core/EcsContext.h"
#include "core/FeatureComputeService.h"
#include "core/JobSystem.h"
#include "core/component/CTopoShape.h"
#include "core/component/TopoShapePresentation.h"
#include "feature/Feature.h"
#include "feature/FeatureBody.h"
#include "feature/FeatureManager.h"
#include "renderer/Context.h"
#include "editor/UI/TreeViewPanel/treesync.h"
#include "core/log.h"

#include <Core/Engine.h>
#include <Core/Global/ServiceLocator.h>
#include <Core/SceneSystem/SceneUtils.h>
#include <Ecs/EntityInfoManager.h>
#include <Ecs/EntityInfoOps.h>
#include <Ecs/MaterialOps.h>
#include <Ecs/RenderableOps.h>
#include <Ecs/Scene.h>
#include <Ecs/TransformManager.h>
#include <Rendering/Data/Texture.h>
#include <Rendering/Geometry/Vertex.h>
#include <Rendering/Resources/Mesh.h>
#include <Rendering/Resources/Model.h>
#include <Rendering/Settings/EPrimitiveMode.h>

#include <TopoShape.h>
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
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace MOON
{
	namespace
	{
		/** Protects the scene, ECS rows, FeatureManager and presentation maps (see
		 * FeatureEntity::SceneLock). Recursive: a guarded call may enter another one. */
		std::recursive_mutex g_sceneMutex;
	}

	namespace FeatureEntity
	{
		SceneLock::SceneLock()
		{
			FeatureComputeService::Get().EnterForeground();
			g_sceneMutex.lock();
		}

		SceneLock::~SceneLock()
		{
			g_sceneMutex.unlock();
			FeatureComputeService::Get().LeaveForeground();
		}

		::Ecs::Entity EntityOf(Feature const& p_feature)
		{
			SceneLock lock;
			return EcsContext::Instance().GetFeatureManager().FindEntity(&p_feature);
		}

		Feature* FeatureOfEntity(::Ecs::Entity p_entity)
		{
			SceneLock lock;
			if (p_entity.isNull())
			{
				return nullptr;
			}
			return EcsContext::Instance().GetFeatureManager().Find(p_entity);
		}

		Ecs::Scene* CurrentScene()
		{
			SceneLock lock;
			if (!Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>())
			{
				return nullptr;
			}
			return GetService(Editor::Core::Context).sceneManager.GetCurrentScene();
		}

		::Ecs::Entity Create(Feature& p_feature)
		{
			SceneLock lock;
			::Ecs::Entity existing = EntityOf(p_feature);
			if (!existing.isNull())
			{
				return existing;
			}
			if (!Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>())
			{
				return {};
			}
			auto& context = GetService(Editor::Core::Context);
			Ecs::Scene* scene = context.sceneManager.GetCurrentScene();
			if (scene == nullptr)
			{
				return {};
			}

			Core::Engine& engine = context.engine;
			::Ecs::Entity const entity
				= engine.CreateEntity(p_feature.GetName(), p_feature.GetTag());
			scene->AddEntity(entity);
			EcsContext::Instance().GetFeatureManager().Attach(entity, &p_feature);

			if (FeatureBody* body = p_feature.getBody())
			{
				if (::Ecs::Entity const bodyNode = body->GetEntity(); !bodyNode.isNull())
				{
					::Ecs::SetParent(*scene, entity, bodyNode);
				}
			}

			TopoShapePresentation::Instance().Ensure(
				engine, *scene, entity, p_feature.GetName());
			GetTreeViewSync.Add(entity);
			SyncPose(p_feature);
			if (!p_feature.GetTopoShape().isNull())
			{
				RequestDiscretization(p_feature);
			}
			return entity;
		}

		void RemoveFromScene(Feature& p_feature)
		{
			SceneLock lock;
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			GetTreeViewSync.Remove(entity);
			// Drop the entity's generation and hidden names. A running job works from its own
			// shape handle and drops its result when it finds no generation/handle at install.
			CancelDiscretization(entity);
			if (!Core::Global::ServiceLocator::IsProvided<Editor::Core::Context>())
			{
				return;
			}
			auto& context = GetService(Editor::Core::Context);
			if (Ecs::Scene* scene = context.sceneManager.GetCurrentScene();
				scene != nullptr && scene->HasEntity(entity))
			{
				Core::SceneSystem::DestroyEntityTree(context.engine, *scene, entity);
			}
		}

		void Destroy(Feature* p_feature)
		{
			SceneLock lock;
			if (p_feature == nullptr)
			{
				return;
			}
			RemoveFromScene(*p_feature);
			delete p_feature;
		}

		void ClearBody(FeatureBody& p_body)
		{
			SceneLock lock;
			const std::vector<Feature*> features = p_body.getFeatures();
			for (Feature* feature : features)
			{
				if (feature != nullptr)
				{
					RemoveFromScene(*feature);
				}
			}
			for (Feature* feature : features)
			{
				delete feature;
			}
		}

		bool IsSelfActive(Feature const& p_feature)
		{
			SceneLock lock;
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return true;
			}
			Ecs::Scene* scene = CurrentScene();
			if (scene == nullptr)
			{
				return true;
			}
			return scene->GetManagers().GetEntityInfoManager().IsActiveSelf(entity);
		}

		bool IsActive(Feature const& p_feature)
		{
			SceneLock lock;
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return true;
			}
			Ecs::Scene* scene = CurrentScene();
			if (scene == nullptr)
			{
				return true;
			}
			return scene->GetManagers().GetEntityInfoManager().IsActive(entity);
		}

		void SetActive(Feature& p_feature, bool p_active)
		{
			SceneLock lock;
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			if (Ecs::Scene* scene = CurrentScene())
			{
				::Ecs::SetActiveRecursive(*scene, entity, p_active);
				// The batched face/edge/vertex indices are filtered by the active flags. A
				// shape that was discretized while this feature was hidden therefore needs its
				// visible subset rebuilt when it comes back on screen.
				if (p_active) {
					if (auto* handle = TopoShapePresentation::Instance().Find(entity)) {
						handle->updateChildBuffer();
					}
				}
			}
		}

		void SetName(Feature& p_feature, const std::string& p_name)
		{
			SceneLock lock;
			p_feature.SetName(p_name);
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			if (Ecs::Scene* scene = CurrentScene())
			{
				::Ecs::EntityInfoManager& infos
					= scene->GetManagers().GetEntityInfoManager();
				if (infos.HasComponent(entity))
				{
					infos.SetName(entity, p_name);
				}
			}
		}

		void SetTag(Feature& p_feature, const std::string& p_tag)
		{
			SceneLock lock;
			p_feature.SetTag(p_tag);
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			if (Ecs::Scene* scene = CurrentScene())
			{
				::Ecs::EntityInfoManager& infos
					= scene->GetManagers().GetEntityInfoManager();
				if (infos.HasComponent(entity))
				{
					infos.SetTag(entity, p_tag);
				}
			}
		}

		void SyncPose(Feature& p_feature)
		{
			SceneLock lock;
			p_feature.transform.Reset();
			::Ecs::Entity const entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return;
			}
			Ecs::Scene* scene = CurrentScene();
			if (scene == nullptr)
			{
				return;
			}
			Ecs::TransformManager& transforms = scene->GetManagers().GetTransformManager();
			if (!transforms.HasComponent(entity))
			{
				return;
			}
			const Ecs::TransformManager::Instance instance = transforms.GetInstance(entity);
			p_feature.transform.SetLocalMatrix(transforms.GetLocalMatrix(instance));
			p_feature.transform.SetLocalPosition(transforms.GetLocalPosition(instance));
			p_feature.transform.SetWorldPose(
				transforms.GetWorldPosition(instance),
				transforms.GetWorldForward(instance),
				transforms.GetWorldRight(instance),
				transforms.GetWorldUp(instance));
		}

		void SyncPoseForEntity(::Ecs::Entity p_entity)
		{
			SceneLock lock;
			if (Feature* feature = FeatureOfEntity(p_entity))
			{
				SyncPose(*feature);
			}
		}

		void SyncAllPoses()
		{
			SceneLock lock;
			for (FeatureBody* body : FeatureBody::All())
			{
				if (body == nullptr)
				{
					continue;
				}
				for (Feature* feature : body->getFeatures())
				{
					if (feature != nullptr)
					{
						SyncPose(*feature);
					}
				}
			}
		}

		void RefreshPresentation(Feature const& p_feature)
		{
			SceneLock lock;
			if (::Ecs::Entity const entity = EntityOf(p_feature); !entity.isNull())
			{
				RequestDiscretization(entity);
			}
		}
	}
}

// ===========================================================================
// Asynchronous TopoShape discretization tool
//
// Public entry points are declared in FeatureEntity.h. Everything below is the
// implementation:
//   - RequestDiscretization: bump the entity's generation and queue ONE background build on the
//     feature compute service's job queue. The feature chain returns immediately.
//   - FeatureComputeService: the single worker thread that runs feature-chain TopoShape work and
//     discretization. It tessellates the shape handle taken through FeatureManager (no TopoShape
//     snapshot) with no feature execute/refine step running beside it.
//   - the apply job (JobSystem): takes SceneLock, drops itself if a newer request superseded it,
//     and runs the whole old CTopoShape update (topology child entities, meshes/models, view
//     data, visible subsets). Replacing meshes needs no render barrier: draw commands name
//     backend resource handles, and destroying a mesh records ordered destroy commands.
//   - SceneLock: the editor thread holds it for UI events and frame recording; the apply job only
//     takes it to install. The render thread never takes it.
// ===========================================================================
namespace MOON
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
		if (p_solidIndex < 0) {
			return Maths::FVector4{ 0.85f, 0.85f, 0.88f, 1.0f };
		}
		if (p_solidIndex == 0) {
			return Maths::FVector4{ 1.0f, 1.0f, 1.0f, 1.0f };
		}
		const float hue = std::fmod(p_solidIndex * 137.508f, 360.0f) / 360.0f;
		const auto rgb = HsvToRgb(hue, 0.38f, 0.95f);
		return Maths::FVector4{ rgb.x, rgb.y, rgb.z, 1.0f };
	}

	/// Creates a topology entity through the engine and enters it in the scene.
	::Ecs::Entity CreateTopoEntity(Core::Engine* p_engine, Ecs::Scene& p_scene,
		const std::string& p_name, const std::string& p_tag)
	{
		if (p_engine == nullptr)
		{
			return {};
		}
		::Ecs::Entity const entity = p_engine->CreateEntity(p_name, p_tag);
		p_scene.AddEntity(entity);
		return entity;
	}

		/** One face leaf: a non-empty domain of the shape, in face-explorer order. */
		struct FaceLeafData
		{
			/// The original face/domain index, used for the leaf name and picking.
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
			/// The ordinal in the valid-edge list; the leaf is named Edge_<nameIndex>.
			int nameIndex = 0;
			/// The index into the global edge map / edgeShells.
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
			/// Offset in pointVertices (one point, so also the point index).
			int vertexOffset = 0;
			int pointIndex = 0;
		};

		/** Pure CPU result of one tessellation. No scene/entity/mesh pointers in here. */
		struct DiscretizationResult
		{
			bool isNull = true;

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

		/** Fills shellSolid/faceSolidShell/edgeShells/vertexShells from the shape's topology. */
		void BuildTopology(const TopoDS_Shape& p_shape, DiscretizationResult& p_result)
		{
			TopTools_IndexedMapOfShape solidMap;
			TopTools_IndexedMapOfShape shellMap;
			for (TopExp_Explorer ex(p_shape, TopAbs_SOLID); ex.More(); ex.Next()) {
				solidMap.Add(ex.Current());
			}
			for (TopExp_Explorer ex(p_shape, TopAbs_SHELL); ex.More(); ex.Next()) {
				shellMap.Add(ex.Current());
			}

			TopTools_IndexedDataMapOfShapeListOfShape shell2Solid;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_SHELL, TopAbs_SOLID, shell2Solid);
			p_result.shellSolid.assign(shellMap.Extent(), -1);
			for (int i = 1; i <= shellMap.Extent(); ++i) {
				const TopoDS_Shape& shell = shellMap(i);
				if (shell2Solid.Contains(shell)) {
					const auto& solids = shell2Solid.FindFromKey(shell);
					if (!solids.IsEmpty()) {
						p_result.shellSolid[i - 1] = solidMap.FindIndex(solids.First()) - 1;
					}
				}
			}

			TopTools_IndexedDataMapOfShapeListOfShape face2Solid;
			TopTools_IndexedDataMapOfShapeListOfShape face2Shell;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_FACE, TopAbs_SOLID, face2Solid);
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_FACE, TopAbs_SHELL, face2Shell);
			for (TopExp_Explorer ex(p_shape, TopAbs_FACE); ex.More(); ex.Next()) {
				const TopoDS_Shape& face = ex.Current();
				int solidIdx = -1;
				int shellIdx = -1;
				if (face2Solid.Contains(face)) {
					const auto& solids = face2Solid.FindFromKey(face);
					if (!solids.IsEmpty()) {
						solidIdx = solidMap.FindIndex(solids.First()) - 1;
					}
				}
				if (face2Shell.Contains(face)) {
					const auto& shells = face2Shell.FindFromKey(face);
					if (!shells.IsEmpty()) {
						shellIdx = shellMap.FindIndex(shells.First()) - 1;
					}
				}
				p_result.faceSolidShell.emplace_back(solidIdx, shellIdx);
			}

			TopTools_IndexedMapOfShape edgeMap;
			TopExp::MapShapes(p_shape, TopAbs_EDGE, edgeMap);
			TopTools_IndexedDataMapOfShapeListOfShape edge2Shell;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_EDGE, TopAbs_SHELL, edge2Shell);
			for (int i = 1; i <= edgeMap.Extent(); ++i) {
				const TopoDS_Shape& edge = edgeMap(i);
				std::vector<int> shells;
				if (edge2Shell.Contains(edge)) {
					const auto& shellsOfEdge = edge2Shell.FindFromKey(edge);
					for (TopTools_ListIteratorOfListOfShape it(shellsOfEdge); it.More(); it.Next()) {
						const int shellIdx = shellMap.FindIndex(it.Value()) - 1;
						if (std::find(shells.begin(), shells.end(), shellIdx) == shells.end()) {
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
			for (int i = 1; i <= vertexMap.Extent(); ++i) {
				const TopoDS_Shape& vertex = vertexMap(i);
				std::vector<int> shells;
				if (vertex2Shell.Contains(vertex)) {
					const auto& shellsOfVertex = vertex2Shell.FindFromKey(vertex);
					for (TopTools_ListIteratorOfListOfShape it(shellsOfVertex); it.More(); it.Next()) {
						const int shellIdx = shellMap.FindIndex(it.Value()) - 1;
						if (std::find(shells.begin(), shells.end(), shellIdx) == shells.end()) {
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
			for (int i = 0; i < static_cast<int>(domains.size()); ++i) {
				const auto& domain = domains[i];
				if (domain.facets.empty()) {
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
				for (size_t k = 0; k < domain.points.size(); ++k) {
					const auto& point = domain.points[k];
					const auto& uv = domain.uvs[k];
					const auto& normal = domain.normals[k];
					::Rendering::Geometry::VertexBVH vertex;
					vertex.position = Maths::FVector3{
						static_cast<float>(point.x),
						static_cast<float>(point.y),
						static_cast<float>(point.z) };
					vertex.texCoords = Maths::FVector2{
						static_cast<float>(uv.x),
						static_cast<float>(uv.y) };
					vertex.normals = Maths::FVector3{
						static_cast<float>(normal.x),
						static_cast<float>(normal.y),
						static_cast<float>(normal.z) };
					vertex.domainId = domainId;
					p_result.faceVertices.push_back(vertex);
				}
				for (const auto& facet : domain.facets) {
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
			if (p_shape.IsNull()) {
				return;
			}

			TopTools_IndexedDataMapOfShapeListOfShape edge2Face;
			TopExp::MapShapesAndAncestors(p_shape, TopAbs_EDGE, TopAbs_FACE, edge2Face);
			TopTools_IndexedMapOfShape edgeMap;
			TopExp::MapShapes(p_shape, TopAbs_EDGE, edgeMap);

			for (int i = 1; i <= edgeMap.Extent(); ++i) {
				const TopoDS_Edge& edge = TopoDS::Edge(edgeMap(i));
				std::vector<gp_Pnt> points;
				bool valid = Part::Tools::getPolygon3D(edge, points);
				if (!valid) {
					const int faceIndex = edge2Face.FindIndex(edge);
					if (faceIndex >= 1) {
						const auto& faces = edge2Face.FindFromIndex(faceIndex);
						if (!faces.IsEmpty()) {
							const TopoDS_Face& face = TopoDS::Face(faces.First());
							valid = Part::Tools::getPolygonOnTriangulation(edge, face, points);
						}
					}
				}
				if (!valid || points.empty()) {
					continue;
				}

				const int validOrdinal = static_cast<int>(p_result.edgeLeaves.size());
				EdgeLeafData leaf;
				leaf.nameIndex = validOrdinal;
				leaf.globalEdgeIndex = i - 1;
				if (leaf.globalEdgeIndex < static_cast<int>(p_result.edgeShells.size())) {
					leaf.shells = p_result.edgeShells[leaf.globalEdgeIndex];
				}
				leaf.vertexOffset = static_cast<int>(p_result.lineVertices.size());
				leaf.vertexCount = static_cast<int>(points.size());
				leaf.indexOffset = static_cast<int>(p_result.lineIndices.size());
				leaf.indexCount = std::max(0, (static_cast<int>(points.size()) - 1) * 2);

				const int base = leaf.vertexOffset;
				for (int k = 0; k < static_cast<int>(points.size()); ++k) {
					const gp_Pnt& point = points[k];
					::Rendering::Geometry::VertexBVH vertex;
					vertex.position = Maths::FVector3{
						static_cast<float>(point.X()),
						static_cast<float>(point.Y()),
						static_cast<float>(point.Z()) };
					// domainId.y is the first leaf's picking id, patched when the job installs.
					vertex.domainId = { static_cast<float>(validOrdinal), 0.0f };
					p_result.lineVertices.push_back(vertex);
				}
				for (int k = 0; k + 1 < static_cast<int>(points.size()); ++k) {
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
			if (p_shape.IsNull()) {
				return;
			}

			TopTools_IndexedMapOfShape vertexMap;
			TopExp::MapShapes(p_shape, TopAbs_VERTEX, vertexMap);
			for (int i = 1; i <= vertexMap.Extent(); ++i) {
				const gp_Pnt point = BRep_Tool::Pnt(TopoDS::Vertex(vertexMap(i)));
				const Maths::FVector3 position{
					static_cast<float>(point.X()),
					static_cast<float>(point.Y()),
					static_cast<float>(point.Z()) };

				VertexLeafData leaf;
				leaf.vertexIndex = i - 1;
				if (i - 1 < static_cast<int>(p_result.vertexShells.size())) {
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

		DiscretizationResult BuildDiscretization(Part::TopoShape& p_shape, double p_accuracy)
		{
			DiscretizationResult result;
			if (p_shape.isNull() || p_shape.getShape().IsNull()) {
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

		// ---------------------------------------------------------------------------
		// Async TopoShape discretization state (accessed under SceneLock; shape work itself runs
		// on the compute service and the apply job only installs results)
		// ---------------------------------------------------------------------------

		/** Latest requested discretization generation per entity. A job whose generation is no
		 * longer current is dropped after it finishes tessellating (latest-wins). */
		std::unordered_map<::Ecs::Entity, uint64_t, utils::Entity::Hasher> g_generations;
		/** Hidden node names from the document, applied whenever a shape is rebuilt. */
		std::unordered_map<::Ecs::Entity, std::vector<std::string>, utils::Entity::Hasher>
			g_hiddenActors;
		/** Switches off every descendant whose name matches. All matches are hidden: a shared
		 * edge/vertex has one leaf per shell with the same name. */
		void HideMatchingNames(
			Ecs::Scene& p_scene,
			::Ecs::Entity p_parent,
			const std::string& p_name)
		{
			::Ecs::EntityInfoManager& infos = p_scene.GetManagers().GetEntityInfoManager();
			for (const ::Ecs::Entity child : ::Ecs::ChildrenOf(p_scene, p_parent)) {
				if (infos.GetName(child) == p_name) {
					::Ecs::SetActiveRecursive(p_scene, child, false);
				}
				HideMatchingNames(p_scene, child, p_name);
			}
		}

		void DeduplicateNames(std::vector<std::string>& p_names)
		{
			std::vector<std::string> unique;
			unique.reserve(p_names.size());
			for (const std::string& name : p_names) {
				if (std::find(unique.begin(), unique.end(), name) == unique.end()) {
					unique.push_back(name);
				}
			}
			p_names = std::move(unique);
		}

		/** Destroys the previous topology leaves and group entities of a shape handle. The
		 * render anchors (AllFaces/AllEdges/AllVertices) and their models stay. */
		void DestroyTopology(Core::ECS::Components::CTopoShape& p_handle)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			Core::Engine* const engine = p_handle.GetEngine();
			auto& data = p_handle.ViewData();
			if (scene == nullptr) {
				data.faceActors.clear();
				data.edgeActors.clear();
				data.vertexActors.clear();
				data.topoGroupList.clear();
				return;
			}

			std::vector<::Ecs::Entity> toDestroy;
			const auto collectLeaves = [&](const auto& p_entities) {
				for (const ::Ecs::Entity entity : p_entities) {
					if (!entity.isNull() && scene->HasEntity(entity)) {
						toDestroy.push_back(entity);
					}
				}
			};
			collectLeaves(data.faceActors);
			collectLeaves(data.edgeActors);
			collectLeaves(data.vertexActors);

			std::vector<::Ecs::Entity> shells;
			std::vector<::Ecs::Entity> solids;
			std::vector<::Ecs::Entity> fallbacks;
			for (const ::Ecs::Entity entity : data.topoGroupList) {
				if (!entity.isNull() && scene->HasEntity(entity)) {
					const std::string& tag
						= scene->GetManagers().GetEntityInfoManager().GetTag(entity);
					if (tag == "Shell") {
						shells.push_back(entity);
					}
					else if (tag == "Solid") {
						solids.push_back(entity);
					}
					else {
						fallbacks.push_back(entity);
					}
				}
			}
			toDestroy.insert(toDestroy.end(), shells.begin(), shells.end());
			toDestroy.insert(toDestroy.end(), solids.begin(), solids.end());
			toDestroy.insert(toDestroy.end(), fallbacks.begin(), fallbacks.end());
			if (engine != nullptr) {
				for (const ::Ecs::Entity entity : toDestroy) {
					Core::SceneSystem::DestroyEntityTree(*engine, *scene, entity);
				}
			}

			data.faceActors.clear();
			data.edgeActors.clear();
			data.vertexActors.clear();
			data.topoGroupList.clear();
			data.shellGroups.clear();
			data.solidGroups.clear();
			data.fallbackGroups.clear();
			data.lineMesh = nullptr;
			data.vertexMesh = nullptr;
			data.edgeIndexRanges.clear();
			data.edgeLeafActors.clear();
			data.vertexIndexRanges.clear();
			data.vertexLeafActors.clear();
			data.faceSolidShell.clear();
			data.shellSolid.clear();
			data.edgeShells.clear();
			data.vertexShells.clear();
		}

		/** The topology group entity (Faces / Edges / Vertices, or Solid_k / Shell_k), made when
		 * it is not there yet. Same hierarchy the old CTopoShape::getOrCreateTopoGroup built. */
		::Ecs::Entity GetOrCreateTopoGroup(
			Core::ECS::Components::CTopoShape& p_handle,
			int p_shellIndex,
			const std::string& p_fallbackName)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			Core::Engine* const engine = p_handle.GetEngine();
			if (scene == nullptr) {
				return {};
			}
			auto& data = p_handle.ViewData();

			if (p_shellIndex < 0) {
				::Ecs::Entity& groupEntity = data.fallbackGroups[p_fallbackName];
				if (groupEntity.isNull()) {
					groupEntity = CreateTopoEntity(
						engine, *scene, p_fallbackName, "TopoGroup");
					::Ecs::SetParent(*scene, groupEntity, p_handle.GetEntity());
					data.topoGroupList.push_back(groupEntity);
				}
				return groupEntity;
			}

			auto it = data.shellGroups.find(p_shellIndex);
			::Ecs::Entity shellEntity = it != data.shellGroups.end() ? it->second : ::Ecs::Entity{};
			if (shellEntity.isNull()) {
				::Ecs::Entity parentEntity = p_handle.GetEntity();
				const int solidIdx = p_shellIndex < static_cast<int>(data.shellSolid.size())
					? data.shellSolid[p_shellIndex]
					: -1;
				if (solidIdx >= 0) {
					const std::string solidName = "Solid_" + std::to_string(solidIdx);
					::Ecs::Entity solidEntity = data.solidGroups[solidIdx];
					if (solidEntity.isNull()) {
						solidEntity = CreateTopoEntity(engine, *scene, solidName, "Solid");
						::Ecs::SetParent(*scene, solidEntity, p_handle.GetEntity());
						data.topoGroupList.push_back(solidEntity);
						data.solidGroups[solidIdx] = solidEntity;
					}
					parentEntity = solidEntity;
				}

				const std::string shellName = "Shell_" + std::to_string(p_shellIndex);
				shellEntity = CreateTopoEntity(engine, *scene, shellName, "Shell");
				::Ecs::SetParent(*scene, shellEntity, parentEntity);
				data.topoGroupList.push_back(shellEntity);
				data.shellGroups[p_shellIndex] = shellEntity;
			}

			::Ecs::Entity group = ::Ecs::ChildEntityByName(*scene, shellEntity, p_fallbackName.c_str());
			if (group.isNull()) {
				group = CreateTopoEntity(engine, *scene, p_fallbackName, "TopoGroup");
				::Ecs::SetParent(*scene, group, shellEntity);
				data.topoGroupList.push_back(group);
			}
			return group;
		}

		void ApplyHiddenNames(
			Core::ECS::Components::CTopoShape& p_handle,
			const std::vector<std::string>& p_names)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			if (scene == nullptr || p_names.empty()) {
				return;
			}
			for (const std::string& name : p_names) {
				HideMatchingNames(*scene, p_handle.GetEntity(), name);
			}
		}

		// ---- visible subsets (moved from CTopoShape) --------------------------------
		// The batched face/edge/vertex meshes keep their full index buffer; these rebuild the
		// visible index ranges from the current active flags. The discretization job calls them
		// right
		// after filling the meshes, and the eye toggles call them through
		// FeatureEntity::RefreshVisibility().

		void UpdateChildMesh(Core::ECS::Components::CTopoShape& p_handle)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			if (scene == nullptr) {
				return;
			}
			auto& data = p_handle.ViewData();
			data.curOpaqueChildMesh.clear();
			data.curTransparentChildMesh.clear();
			for (int i = 0; i < static_cast<int>(data.curOpaqueChildMeshIndex.size()); ++i) {
				const int id = data.curOpaqueChildMeshIndex[i];
				if (id < static_cast<int>(data.faceActors.size())
					&& scene->GetManagers().GetEntityInfoManager().IsActive(data.faceActors[id])) {
					data.curOpaqueChildMesh.push_back(data.childMeshInfos[id]);
				}
			}
			for (int i = 0; i < static_cast<int>(data.curTransparentChildMeshIndex.size()); ++i) {
				const int id = data.curTransparentChildMeshIndex[i];
				if (id < static_cast<int>(data.faceActors.size())
					&& scene->GetManagers().GetEntityInfoManager().IsActive(data.faceActors[id])) {
					data.curTransparentChildMesh.push_back(data.childMeshInfos[id]);
				}
			}
			auto* const model = Ecs::ModelOf(*scene, p_handle.ChildOf("AllFaces"));
			if (model == nullptr) {
				return;
			}
			auto* const mesh = model->GetMesh(0);
			if (mesh == nullptr) {
				// The first discretization has not landed yet: there is nothing to re-upload.
				return;
			}
			mesh->UploadIndices(data.curOpaqueChildMesh, 0);
			mesh->UploadIndices(data.curTransparentChildMesh, 1);
		}

		void UpdateEdgeMesh(Core::ECS::Components::CTopoShape& p_handle)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			auto& data = p_handle.ViewData();
			if (data.lineMesh == nullptr) {
				return;
			}
			const size_t edgeCount = data.edgeIndexRanges.size();
			if (edgeCount != data.edgeLeafActors.size()) {
				return;
			}

			// An edge is visible when at least one of its leaf actors is active; IsActive
			// already walks up the ancestors, so unchecking an "Edges" group, a Shell or a
			// Solid hides every edge below it.
			const auto& allIndices = data.lineMesh->GetIndices();
			std::vector<uint32_t> visibleIndices;
			for (size_t i = 0; i < edgeCount; ++i) {
				bool visible = false;
				for (const ::Ecs::Entity leaf : data.edgeLeafActors[i]) {
					if (scene == nullptr
						|| scene->GetManagers().GetEntityInfoManager().IsActive(leaf)) {
						visible = true;
						break;
					}
				}
				if (!visible) {
					continue;
				}
				const auto& range = data.edgeIndexRanges[i];
				for (int k = 0; k < range.second; ++k) {
					visibleIndices.push_back(allIndices[range.first + k]);
				}
			}
			data.lineMesh->UploadIndices(visibleIndices, 0);
		}

		void UpdateVertexMesh(Core::ECS::Components::CTopoShape& p_handle)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			auto& data = p_handle.ViewData();
			if (data.vertexMesh == nullptr) {
				return;
			}
			const size_t vertexCount = data.vertexIndexRanges.size();
			if (vertexCount != data.vertexLeafActors.size()) {
				return;
			}

			// A vertex is drawn while at least one of its leaf actors is active; IsActive
			// walks up the ancestors, so unchecking a "Vertices" group, a Shell or a Solid
			// hides the dots below it - the way it hides its edges.
			const auto& allIndices = data.vertexMesh->GetIndices();
			std::vector<uint32_t> visibleIndices;
			visibleIndices.reserve(allIndices.size());
			for (size_t i = 0; i < vertexCount; ++i) {
				bool visible = false;
				for (const ::Ecs::Entity leaf : data.vertexLeafActors[i]) {
					if (scene == nullptr
						|| scene->GetManagers().GetEntityInfoManager().IsActive(leaf)) {
						visible = true;
						break;
					}
				}
				if (!visible) {
					continue;
				}
				const auto& range = data.vertexIndexRanges[i];
				for (int k = 0; k < range.second; ++k) {
					visibleIndices.push_back(allIndices[range.first + k]);
				}
			}
			data.vertexMesh->UploadIndices(visibleIndices, 0);
		}

		void RefreshVisibilityInternal(Core::ECS::Components::CTopoShape& p_handle)
		{
			UpdateChildMesh(p_handle);
			UpdateEdgeMesh(p_handle);
			UpdateVertexMesh(p_handle);
		}

		/** Tears down the presentation data of a shape that became null. */
		void ClearDisplay(Core::ECS::Components::CTopoShape& p_handle)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			auto& data = p_handle.ViewData();
			if (scene != nullptr) {
				const auto clearModel = [&](const char* p_childName) {
					const ::Ecs::Entity child = p_handle.ChildOf(p_childName);
					if (!child.isNull()) {
						if (auto* model = Ecs::ModelOf(*scene, child)) {
							model->ClearMeshes();
							model->computeBoxAndShpere();
						}
					}
				};
				clearModel("AllFaces");
				clearModel("AllEdges");
				clearModel("AllVertices");
			}
			data.childMeshInfos.clear();
			data.domainIndexToFaceChildIndex.clear();
			data.domainColors.clear();
			data.faceSolidShell.clear();
			data.shellSolid.clear();
			data.edgeShells.clear();
			data.vertexShells.clear();
			data.edgeIndexRanges.clear();
			data.edgeLeafActors.clear();
			data.vertexIndexRanges.clear();
			data.vertexLeafActors.clear();
			data.vertexPositions.clear();
			data.lineMesh = nullptr;
			data.vertexMesh = nullptr;
			p_handle.SetDomainColors({});
		}

		/** Creates the topology entities, meshes and models from a finished job result. Called by
		 * the discretization job under SceneLock. Old meshes can be dropped here: their destroy
		 * commands are ordered after the draws that named their backend handles. */
		void ApplyResult(
			Core::ECS::Components::CTopoShape& p_handle,
			DiscretizationResult& p_result)
		{
			Ecs::Scene* const scene = p_handle.GetScene();
			Core::Engine* const engine = p_handle.GetEngine();
			if (scene == nullptr) {
				return;
			}
			auto& data = p_handle.ViewData();

			// Names the document hid before the asynchronous topology existed; they stay in
			// g_hiddenActors so a rebuild hides the freshly created nodes again.
			std::vector<std::string> hiddenNames;
			if (const auto it = g_hiddenActors.find(p_handle.GetEntity());
				it != g_hiddenActors.end()) {
				hiddenNames = it->second;
			}

			DestroyTopology(p_handle);

			if (p_result.isNull) {
				ClearDisplay(p_handle);
				ApplyHiddenNames(p_handle, hiddenNames);
				GetTreeViewSync.Refresh();
				return;
			}

			data.faceSolidShell = p_result.faceSolidShell;
			data.shellSolid = p_result.shellSolid;
			data.edgeShells = p_result.edgeShells;
			data.vertexShells = p_result.vertexShells;
			data.domainIndexToFaceChildIndex = p_result.domainIndexToFaceChildIndex;

			// ---- faces ----------------------------------------------------------------
			const ::Ecs::Entity faceChild = p_handle.ChildOf("AllFaces");
			data.faceActors.clear();
			data.childMeshInfos.clear();
			data.childMeshInfos.reserve(p_result.faceLeaves.size());
			for (const FaceLeafData& leaf : p_result.faceLeaves) {
				const ::Ecs::Entity faceEntity = CreateTopoEntity(
					engine, *scene, "Face_" + std::to_string(leaf.domainIndex), "TopoFace");
				::Ecs::SetParent(*scene, faceEntity,
					GetOrCreateTopoGroup(p_handle, leaf.shell, "Faces"));
				data.faceActors.push_back(faceEntity);
				data.childMeshInfos.emplace_back(leaf.indexOffset, leaf.indexCount);
				const float pickingId
					= static_cast<float>(::Ecs::GetEntityIndex(faceEntity) + 1);
				for (int k = 0; k < leaf.vertexCount; ++k) {
					p_result.faceVertices[leaf.vertexOffset + k].domainId.y = pickingId;
				}
			}
			{
				auto* faceMesh = new ::Rendering::Resources::Mesh(
					p_result.faceVertices,
					p_result.faceIndices,
					0,
					::Rendering::Settings::EPrimitiveMode::TRIANGLES);
				faceMesh->AddSubRangeBuffer();
				faceMesh->AddMaterial(1, 1);

				auto* model = Ecs::ModelOf(*scene, faceChild);
				if (model != nullptr) {
					model->GetMaterialNames().emplace_back("Face");
					model->ClearMeshes();
					model->AddMesh(faceMesh);
					faceMesh->ComputeBoundingSphereAndBox();
					model->computeBoxAndShpere();
				}
				else {
					delete faceMesh;
				}

				if (!p_result.domainColors.empty()) {
					::Rendering::Settings::TextureDesc desc;
					desc.isTextureBuffer = true;
					desc.internalFormat = ::Rendering::Settings::EInternalFormat::RGBA32F;
					desc.buffetLen = p_result.domainColors.size() * sizeof(Maths::FVector4);
					desc.mutableDesc = ::Rendering::Settings::MutableTextureDesc{
						.data = p_result.domainColors.data()
					};
					::Rendering::Data::Texture* domainColorTex = new ::Rendering::Data::Texture(
						::Rendering::Settings::ETextureType::TEXTURE_BUFFER);
					if (std::getenv("MOON_UNIFORMS") != nullptr) {
						uint64_t hash = 1469598103934665603ull;
						const auto* bytes
							= reinterpret_cast<const uint8_t*>(p_result.domainColors.data());
						for (size_t b = 0; b < desc.buffetLen; ++b) {
							hash = (hash ^ bytes[b]) * 1099511628211ull;
						}
						std::fprintf(stderr,
							"[domain] colors=%zu hash=%016llx first=%.3f,%.3f,%.3f,%.3f\n",
							p_result.domainColors.size(),
							static_cast<unsigned long long>(hash),
							p_result.domainColors[0].x,
							p_result.domainColors[0].y,
							p_result.domainColors[0].z,
							p_result.domainColors[0].w);
						std::fflush(stderr);
					}
					domainColorTex->Allocate(desc);
					if (::Rendering::Data::MaterialInstance* tempMat
						= Ecs::MaterialAtIndex(*scene, faceChild, 0)) {
						tempMat->SetProperty("domainColorTex", domainColorTex);
					}
				}
				p_handle.SetDomainColors(p_result.domainColors);
				p_handle.setChildsMeshTransParent({}, false);
			}

			// ---- edges ----------------------------------------------------------------
			const ::Ecs::Entity edgeChild = p_handle.ChildOf("AllEdges");
			data.edgeActors.clear();
			data.edgeLeafActors.clear();
			data.edgeIndexRanges.clear();
			data.edgeLeafActors.resize(p_result.edgeLeaves.size());
			data.edgeIndexRanges.reserve(p_result.edgeLeaves.size());
			for (int i = 0; i < static_cast<int>(p_result.edgeLeaves.size()); ++i) {
				EdgeLeafData& leaf = p_result.edgeLeaves[i];
				data.edgeIndexRanges.emplace_back(leaf.indexOffset, leaf.indexCount);
				std::vector<int> shells = leaf.shells;
				if (shells.empty()) {
					shells.push_back(-1);
				}
				float subLineId = 0.0f;
				for (size_t s = 0; s < shells.size(); ++s) {
					const ::Ecs::Entity edgeEntity = CreateTopoEntity(
						engine, *scene, "Edge_" + std::to_string(leaf.nameIndex), "TopoEdge");
					::Ecs::SetParent(*scene, edgeEntity,
						GetOrCreateTopoGroup(p_handle, shells[s], "Edges"));
					data.edgeActors.push_back(edgeEntity);
					data.edgeLeafActors[i].push_back(edgeEntity);
					if (s == 0) {
						subLineId
							= static_cast<float>(::Ecs::GetEntityIndex(edgeEntity) + 1);
					}
				}
				for (int k = 0; k < leaf.vertexCount; ++k) {
					p_result.lineVertices[leaf.vertexOffset + k].domainId.y = subLineId;
				}
			}
			{
				auto* lineMesh = new ::Rendering::Resources::Mesh(
					p_result.lineVertices,
					p_result.lineIndices,
					0,
					::Rendering::Settings::EPrimitiveMode::LINES);
				data.lineMesh = lineMesh;
				if (auto* lineModel = Ecs::ModelOf(*scene, edgeChild)) {
					lineModel->GetMaterialNames().emplace_back("Line");
					lineModel->ClearMeshes();
					lineModel->AddMesh(lineMesh);
					lineMesh->ComputeBoundingSphereAndBox();
					lineModel->computeBoxAndShpere();
				}
				else {
					data.lineMesh = nullptr;
					delete lineMesh;
				}
			}

			// ---- vertices -------------------------------------------------------------
			data.vertexActors.clear();
			data.vertexLeafActors.clear();
			data.vertexIndexRanges.clear();
			data.vertexPositions.clear();
			data.vertexLeafActors.resize(p_result.vertexLeaves.size());
			data.vertexIndexRanges.reserve(p_result.vertexLeaves.size());
			for (int i = 0; i < static_cast<int>(p_result.vertexLeaves.size()); ++i) {
				VertexLeafData& leaf = p_result.vertexLeaves[i];
				std::vector<int> shells = leaf.shells;
				if (shells.empty()) {
					shells.push_back(-1);
				}
				float subVertexId = 0.0f;
				for (size_t s = 0; s < shells.size(); ++s) {
					const ::Ecs::Entity vertexEntity = CreateTopoEntity(
						engine, *scene,
						"Vertex_" + std::to_string(leaf.vertexIndex), "TopoVertex");
					::Ecs::SetParent(*scene, vertexEntity,
						GetOrCreateTopoGroup(p_handle, shells[s], "Vertices"));
					data.vertexActors.push_back(vertexEntity);
					data.vertexLeafActors[i].push_back(vertexEntity);
					if (s == 0) {
						subVertexId
							= static_cast<float>(::Ecs::GetEntityIndex(vertexEntity) + 1);
					}
				}
				if (leaf.vertexOffset < static_cast<int>(p_result.pointVertices.size())) {
					p_result.pointVertices[leaf.vertexOffset].domainId.y = subVertexId;
				}
				data.vertexIndexRanges.emplace_back(leaf.pointIndex, 1);
			}
			data.vertexPositions = p_result.vertexPositions;

			const ::Ecs::Entity vertexChild = p_handle.ChildOf("AllVertices");
			if (!vertexChild.isNull()) {
				auto* vertexMesh = new ::Rendering::Resources::Mesh(
					p_result.pointVertices,
					p_result.pointIndices,
					0,
					::Rendering::Settings::EPrimitiveMode::POINTS);
				data.vertexMesh = vertexMesh;
				if (auto* vertexModel = Ecs::ModelOf(*scene, vertexChild)) {
					vertexModel->GetMaterialNames().emplace_back("Point");
					vertexModel->ClearMeshes();
					vertexModel->AddMesh(vertexMesh);
					vertexMesh->ComputeBoundingSphereAndBox();
					vertexModel->computeBoxAndShpere();
				}
				else {
					data.vertexMesh = nullptr;
					delete vertexMesh;
				}
			}

			ApplyHiddenNames(p_handle, hiddenNames);
			// Rebuild the visible subsets so hidden leaves / inactive features do not draw or
			// pick, exactly as the eye toggles expect.
			RefreshVisibilityInternal(p_handle);
			GetTreeViewSync.Refresh();
		}

		// ---- job scheduling ------------------------------------------------------------

		void OnFeatureShapeCommitted(Feature& p_feature)
		{
			FeatureEntity::RequestDiscretization(p_feature);
		}

		/** Queues one shape build for the entity's current shape. Feature entities take the
		 * shape through FeatureManager; a preview/annotation entity falls back to its loose
		 * shape. The build runs on the feature compute service and the result is installed by a JobSystem
		 * apply job. Caller holds SceneLock. */
		void RequestDiscretizationLocked(::Ecs::Entity p_entity)
		{
			if (p_entity.isNull()) {
				return;
			}
			// Only an OCCT shape handle is captured (reference-counted), not a TopoShape copy;
			// it also keeps the geometry alive if the Feature is replaced or deleted meanwhile.
			Feature* const feature
				= EcsContext::Instance().GetFeatureManager().Find(p_entity);
			TopoDS_Shape shape;
			if (feature != nullptr) {
				shape = feature->GetTopoShape().getShape();
			}
			else {
				// A preview/annotation entity has no FeatureManager row; its loose shape is
				// the only one it has.
				auto* const handle = TopoShapePresentation::Instance().Find(p_entity);
				if (handle == nullptr) {
					return;
				}
				shape = handle->GetTopoShape().getShape();
			}
			const uint64_t generation = ++g_generations[p_entity];
			FeatureComputeService::Get().Enqueue([p_entity, generation, shape]() {
				// Shape work: the compute service runs this next to no other OCCT operation (the
				// feature chain dispatches its execute/refine steps to the same thread). It does
				// not touch the scene, so it never takes SceneLock.
				auto result = std::make_shared<DiscretizationResult>();
				try {
					Part::TopoShape workShape(shape);
					*result = BuildDiscretization(workShape, workShape.getAccuracy());
				}
				catch (const std::exception& e) {
					CORE_ERROR("[FeatureEntity] tessellation failed: {0}", e.what());
					return;
				}
				catch (...) {
					CORE_ERROR("[FeatureEntity] tessellation failed");
					return;
				}

				if (FeatureComputeService::Get().IsStopping()) {
					return;
				}

				// Installing the result (topology entities, meshes/models, view data) touches
				// the scene and GL commands, not OCCT shapes: a JobSystem job takes SceneLock
				// for it while the compute service is free for the next shape step.
				auto context = std::make_shared<System::JobSystem::Context>();
				try {
					System::JobSystem::Execute(*context,
						[p_entity, generation, result, context](JobDispatchArgs)
						{
							const FeatureEntity::SceneLock lock;
							const auto current = g_generations.find(p_entity);
							if (current == g_generations.end()
								|| current->second != generation) {
								return; // a newer makeDone() superseded this shape
							}
							auto* const handle
								= TopoShapePresentation::Instance().Find(p_entity);
							if (handle == nullptr || handle->GetScene() == nullptr
								|| !handle->GetScene()->HasEntity(p_entity)) {
								return;
							}
							try {
								ApplyResult(*handle, *result);
							}
							catch (const std::exception& e) {
								CORE_ERROR(
									"[FeatureEntity] applying discretization failed: {0}",
									e.what());
							}
							catch (...) {
								CORE_ERROR("[FeatureEntity] applying discretization failed");
							}
						});
				}
				catch (...) {
					CORE_ERROR("[FeatureEntity] could not start the discretization apply job");
				}
			});
		}
	}

	namespace FeatureEntity
	{
		void Initialize()
		{
			Feature::SetShapeCommitCallback(&OnFeatureShapeCommitted);
		}

		void RequestDiscretization(Feature& p_feature)
		{
			SceneLock lock;
			if (const ::Ecs::Entity entity = EntityOf(p_feature); !entity.isNull()) {
				RequestDiscretizationLocked(entity);
			}
		}

		void RequestDiscretization(::Ecs::Entity p_entity)
		{
			SceneLock lock;
			RequestDiscretizationLocked(p_entity);
		}

		void CancelDiscretization(::Ecs::Entity p_entity)
		{
			SceneLock lock;
			if (p_entity.isNull()) {
				return;
			}
			g_generations.erase(p_entity);
			g_hiddenActors.erase(p_entity);
		}

		void RefreshVisibility(Core::ECS::Components::CTopoShape& p_handle)
		{
			if (p_handle.GetEntity().isNull()) {
				return;
			}
			SceneLock lock;
			RefreshVisibilityInternal(p_handle);
		}

		void SetHiddenActors(::Ecs::Entity p_entity, const std::vector<std::string>& p_names)
		{
			if (p_entity.isNull() || p_names.empty()) {
				return;
			}
			SceneLock lock;
			{
				std::vector<std::string>& stored = g_hiddenActors[p_entity];
				stored.insert(stored.end(), p_names.begin(), p_names.end());
				DeduplicateNames(stored);
			}
			// Hide what already exists; ApplyResult() re-applies the names when the async
			// topology entities arrive.
			auto* const handle = TopoShapePresentation::Instance().Find(p_entity);
			if (handle == nullptr) {
				return;
			}
			if (Ecs::Scene* const scene = handle->GetScene()) {
				for (const std::string& name : p_names) {
					HideMatchingNames(*scene, p_entity, name);
				}
			}
			RefreshVisibilityInternal(*handle);
		}
	}
}
