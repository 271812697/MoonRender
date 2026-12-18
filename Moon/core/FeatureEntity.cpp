#include "core/FeatureEntity.h"

#include "core/EcsContext.h"
#include "core/geometry/GeometryCompletion.h"
#include "core/geometry/GeometryService.h"
#include "core/geometry/GeometryTessellation.h"
#include "feature/FeatureSnapshot.h"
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
#include <base/Matrix.h>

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

		/** The pose cache last sent to the backend for a feature handle. SyncPose compares the
		 * entity's row against this and only records a SetFeatureTransform command when it
		 * changed; the model's transform cache is never written by the editor thread. */
		struct PoseSnapshot
		{
			Maths::FMatrix4 localMatrix = Maths::FMatrix4::Identity;
			Maths::FVector3 localPosition{ 0.0f, 0.0f, 0.0f };
			Maths::FVector3 worldPosition{ 0.0f, 0.0f, 0.0f };
			Maths::FVector3 worldForward{ 0.0f, 0.0f, -1.0f };
			Maths::FVector3 worldRight{ 1.0f, 0.0f, 0.0f };
			Maths::FVector3 worldUp{ 0.0f, 1.0f, 0.0f };

			bool operator==(const PoseSnapshot& p_other) const
			{
				for (int i = 0; i < 16; ++i) {
					if (localMatrix.data[i] != p_other.localMatrix.data[i]) {
						return false;
					}
				}
				const auto same = [](const Maths::FVector3& p_a, const Maths::FVector3& p_b) {
					return p_a.x == p_b.x && p_a.y == p_b.y && p_a.z == p_b.z;
				};
				return same(localPosition, p_other.localPosition)
					&& same(worldPosition, p_other.worldPosition)
					&& same(worldForward, p_other.worldForward)
					&& same(worldRight, p_other.worldRight)
					&& same(worldUp, p_other.worldUp);
			}
		};
		std::unordered_map<uint64_t, PoseSnapshot> g_poseSnapshots;
	}

	namespace FeatureEntity
	{
		SceneLock::SceneLock()
		{
			g_sceneMutex.lock();
		}

		SceneLock::~SceneLock()
		{
			g_sceneMutex.unlock();
		}

		::Ecs::Entity EntityOf(FeatureRef p_feature)
		{
			SceneLock lock;
			return EcsContext::Instance().GetFeatureManager().FindEntity(
				p_feature.GetGeometryHandle());
		}

		::Ecs::Entity EntityOf(Geometry::FeatureHandle p_feature)
		{
			SceneLock lock;
			return EcsContext::Instance().GetFeatureManager().FindEntity(p_feature);
		}

		FeatureRef FeatureOfEntity(::Ecs::Entity p_entity)
		{
			SceneLock lock;
			if (p_entity.isNull())
			{
				return FeatureRef{};
			}
			return FeatureRef(
				EcsContext::Instance().GetFeatureManager().FindHandle(p_entity));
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

		::Ecs::Entity Create(
			Geometry::FeatureHandle p_feature,
			const std::string& p_name,
			const std::string& p_tag,
			FeatureBody* p_body)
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
				= engine.CreateEntity(p_name, p_tag);
			scene->AddEntity(entity);
			EcsContext::Instance().GetFeatureManager().Attach(entity, p_feature);

			if (p_body != nullptr)
			{
				if (::Ecs::Entity const bodyNode = p_body->GetEntity(); !bodyNode.isNull())
				{
					::Ecs::SetParent(*scene, entity, bodyNode);
				}
			}

			TopoShapePresentation::Instance().Ensure(
				engine, *scene, entity, p_name);
			GetTreeViewSync.Add(entity);
			SyncPose(p_feature);
			RequestDiscretization(FeatureRef(p_feature));
			return entity;
		}

		void RemoveFromScene(FeatureRef p_feature)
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

		void Destroy(FeatureRef p_feature)
		{
			SceneLock lock;
			if (!p_feature)
			{
				return;
			}
			const Geometry::FeatureHandle handle = p_feature.GetGeometryHandle();
			RemoveFromScene(p_feature);
			FeatureSnapshotStore::Get().Erase(handle);
			if (FeatureBody* const body = FeatureBody::Containing(handle))
			{
				body->removeFeature(handle);
			}
			g_poseSnapshots.erase(handle.value);
			// The model object is owned by the backend FeatureStore; destroying it is a command.
			if (handle)
			{
				try
				{
					GeometryService::Get().TakeOk(
						GeometryService::Get().DestroyFeature(handle));
				}
				catch (const std::exception& e)
				{
					CORE_ERROR("[FeatureEntity] could not destroy feature: {0}", e.what());
				}
			}
		}

		void ClearBody(FeatureBody& p_body)
		{
			SceneLock lock;
			const std::vector<Geometry::FeatureHandle> handles
				= p_body.getFeatureHandles();
			for (Geometry::FeatureHandle handle : handles)
			{
				if (handle)
				{
					RemoveFromScene(FeatureRef(handle));
				}
			}
			for (Geometry::FeatureHandle handle : handles)
			{
				if (!handle)
				{
					continue;
				}
				p_body.removeFeature(handle);
				g_poseSnapshots.erase(handle.value);
				FeatureSnapshotStore::Get().Erase(handle);
			}
			// The model objects are owned by the backend FeatureStore.
			for (Geometry::FeatureHandle handle : handles)
			{
				if (!handle)
				{
					continue;
				}
				try
				{
					GeometryService::Get().TakeOk(
						GeometryService::Get().DestroyFeature(handle));
				}
				catch (const std::exception& e)
				{
					CORE_ERROR("[FeatureEntity] could not destroy feature: {0}", e.what());
				}
			}
		}

		bool IsSelfActive(FeatureRef p_feature)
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

		bool IsActive(FeatureRef p_feature)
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

		void SetActive(FeatureRef p_feature, bool p_active)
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

		void SetEntityName(Geometry::FeatureHandle p_feature, const std::string& p_name)
		{
			SceneLock lock;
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

		void SetEntityTag(Geometry::FeatureHandle p_feature, const std::string& p_tag)
		{
			SceneLock lock;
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

		bool NameOf(FeatureRef p_feature, std::string& p_name)
		{
			SceneLock lock;
			const ::Ecs::Entity entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return false;
			}
			Ecs::Scene* const scene = CurrentScene();
			if (scene == nullptr)
			{
				return false;
			}
			::Ecs::EntityInfoManager const& infos
				= scene->GetManagers().GetEntityInfoManager();
			if (!infos.HasComponent(entity))
			{
				return false;
			}
			p_name = infos.GetName(entity);
			return true;
		}

		bool TagOf(FeatureRef p_feature, std::string& p_tag)
		{
			SceneLock lock;
			const ::Ecs::Entity entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return false;
			}
			Ecs::Scene* const scene = CurrentScene();
			if (scene == nullptr)
			{
				return false;
			}
			::Ecs::EntityInfoManager const& infos
				= scene->GetManagers().GetEntityInfoManager();
			if (!infos.HasComponent(entity))
			{
				return false;
			}
			p_tag = infos.GetTag(entity);
			return true;
		}

		void SyncPose(FeatureRef p_feature)
		{
			SceneLock lock;
			const Geometry::FeatureHandle handle = p_feature.GetGeometryHandle();
			if (!handle)
			{
				return;
			}
			PoseSnapshot snapshot;
			::Ecs::Entity const entity = EntityOf(handle);
			if (!entity.isNull())
			{
				if (Ecs::Scene* scene = CurrentScene())
				{
					Ecs::TransformManager const& transforms
						= scene->GetManagers().GetTransformManager();
					if (transforms.HasComponent(entity))
					{
						const Ecs::TransformManager::Instance instance
							= transforms.GetInstance(entity);
						snapshot.localMatrix = transforms.GetLocalMatrix(instance);
						snapshot.localPosition = transforms.GetLocalPosition(instance);
						snapshot.worldPosition = transforms.GetWorldPosition(instance);
						snapshot.worldForward = transforms.GetWorldForward(instance);
						snapshot.worldRight = transforms.GetWorldRight(instance);
						snapshot.worldUp = transforms.GetWorldUp(instance);
					}
				}
			}
			const auto existing = g_poseSnapshots.find(handle.value);
			if (existing != g_poseSnapshots.end() && existing->second == snapshot)
			{
				return;
			}
			if (existing == g_poseSnapshots.end() && snapshot == PoseSnapshot())
			{
				// The backend feature cache starts at the identity pose; nothing to send.
				g_poseSnapshots[handle.value] = snapshot;
				return;
			}
			g_poseSnapshots[handle.value] = snapshot;
			const Base::Matrix4D matrix(
				snapshot.localMatrix.data[0], snapshot.localMatrix.data[1],
				snapshot.localMatrix.data[2], snapshot.localMatrix.data[3],
				snapshot.localMatrix.data[4], snapshot.localMatrix.data[5],
				snapshot.localMatrix.data[6], snapshot.localMatrix.data[7],
				snapshot.localMatrix.data[8], snapshot.localMatrix.data[9],
				snapshot.localMatrix.data[10], snapshot.localMatrix.data[11],
				snapshot.localMatrix.data[12], snapshot.localMatrix.data[13],
				snapshot.localMatrix.data[14], snapshot.localMatrix.data[15]);
			GeometryService::Get().SetFeatureTransform(
				handle,
				matrix,
				snapshot.localPosition,
				snapshot.worldPosition,
				snapshot.worldForward,
				snapshot.worldRight,
				snapshot.worldUp);
		}

		void SyncPose(Geometry::FeatureHandle p_feature)
		{
			SyncPose(FeatureRef(p_feature));
		}

		void SyncPoseForEntity(::Ecs::Entity p_entity)
		{
			SceneLock lock;
			const Geometry::FeatureHandle handle
				= EcsContext::Instance().GetFeatureManager().FindHandle(p_entity);
			if (handle)
			{
				SyncPose(handle);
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
				for (Geometry::FeatureHandle handle : body->getFeatureHandles())
				{
					SyncPose(handle);
				}
			}
		}

		void RefreshPresentation(FeatureRef p_feature)
		{
			RequestDiscretization(p_feature);
		}
	}
}

// ===========================================================================
// Asynchronous TopoShape discretization tool
//
// Public entry points are declared in FeatureEntity.h. Everything below is the
// implementation:
//   - RequestDiscretization: bump the entity's generation and queue ONE background tessellation
//     command on the geometry backend. The feature chain returns immediately.
//   - GeometryService/GeometryDriver: the single geometry thread runs feature-chain shape work
//     and builds tessellations from an OCCT shape handle, with no other OCCT operation beside it.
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
		using namespace Geometry;

		/// Creates a topology entity through the engine and enters it in the scene.
		::Ecs::Entity CreateTopoEntity(Core::Engine* p_engine, Ecs::Scene& p_scene,
			const std::string& p_name, const std::string& p_tag)
		{
			if (p_engine == nullptr) {
				return {};
			}
			::Ecs::Entity const entity = p_engine->CreateEntity(p_name, p_tag);
			p_scene.AddEntity(entity);
			return entity;
		}

		// ---------------------------------------------------------------------------
		// Async TopoShape discretization state (accessed under SceneLock; shape work itself runs
		// on the geometry backend and the apply job only installs results)
		// ---------------------------------------------------------------------------

		/** Latest requested discretization generation per entity. A job whose generation is no
		 * longer current is dropped after it finishes tessellating (latest-wins). */
		std::unordered_map<::Ecs::Entity, uint64_t, utils::Entity::Hasher> g_generations;
		/** Global generation source (under SceneLock): every commit/request gets a larger value,
		 * so a one-way recompute's commits can be compared against later editor requests and
		 * against each other. */
		uint64_t g_generationSequence = 0;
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

		/** A feature commit command finished on the geometry thread. The committed shape copy and
		 * the pre-allocated generation are handed to an apply job, which requests the actual
		 * tessellation under SceneLock; the geometry thread never touches the feature/scene. */
		void OnFeatureCommitted(
			void*,
			Geometry::FeatureHandle p_feature,
			uint64_t p_entityTag,
			uint64_t p_generation,
			TopoDS_Shape p_shape)
		{
			if (!p_feature || p_shape.IsNull())
			{
				return;
			}
			auto context = std::make_shared<System::JobSystem::Context>();
			try
			{
				System::JobSystem::Execute(*context,
					[p_feature, p_entityTag, p_generation, p_shape, context](JobDispatchArgs)
					{
						const FeatureEntity::SceneLock lock;
						if (!GeometryService::Get().IsRunning())
						{
							return;
						}
						const ::Ecs::Entity entity = p_feature
							? FeatureEntity::EntityOf(p_feature)
							: ::Ecs::Entity::import(
								static_cast<int32_t>(p_entityTag));
						if (entity.isNull() || FeatureEntity::CurrentScene() == nullptr
							|| !FeatureEntity::CurrentScene()->HasEntity(entity))
						{
							return;
						}
						const auto current = g_generations.find(entity);
						if (current != g_generations.end()
							&& current->second > p_generation)
						{
							return; // superseded by a newer commit/request
						}
						g_generations[entity] = p_generation;
						GeometryService::Get().RequestTessellation(
							p_shape,
							static_cast<uint64_t>(entity.getId()),
							p_generation);
					});
			}
			catch (...)
			{
				CORE_ERROR("[FeatureEntity] could not start the tessellation request job");
			}
		}

		/** Geometry backend finished a background tessellation. Runs on the geometry thread; the
		 * result is installed by a JobSystem apply job under SceneLock, exactly like before. */
		void OnGeometryTessellationReady(
			void*,
			uint64_t p_entityTag,
			uint64_t p_generation,
			std::shared_ptr<Geometry::DiscretizationResult> p_result)
		{
			const ::Ecs::Entity entity
				= ::Ecs::Entity::import(static_cast<int32_t>(p_entityTag));
			auto context = std::make_shared<System::JobSystem::Context>();
			try {
				System::JobSystem::Execute(*context,
					[entity, p_generation, p_result, context](JobDispatchArgs)
					{
						const FeatureEntity::SceneLock lock;
						const auto current = g_generations.find(entity);
						if (current == g_generations.end()
							|| current->second != p_generation) {
							return; // a newer makeDone() superseded this shape
						}
						auto* const handle
							= TopoShapePresentation::Instance().Find(entity);
						if (handle == nullptr || handle->GetScene() == nullptr
							|| !handle->GetScene()->HasEntity(entity)) {
							return;
						}
						if (p_result->hasSourceShape)
						{
							handle->GetTopoShape().setShape(
								p_result->sourceShape);
						}
						try {
							ApplyResult(*handle, *p_result);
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
		}

		/** Queues one background shape build for the entity's current shape. A feature entity is
		 * addressed by its FeatureHandle and the backend reads the current shape itself, so the
		 * editor thread never dereferences the Feature; a preview/annotation entity falls back to
		 * its loose shape. The result is installed by a JobSystem apply job. Caller holds
		 * SceneLock. */
		void RequestDiscretizationLocked(::Ecs::Entity p_entity)
		{
			if (p_entity.isNull()) {
				return;
			}
			const Geometry::FeatureHandle handle
				= EcsContext::Instance().GetFeatureManager().FindHandle(p_entity);
			if (handle) {
				const uint64_t generation = ++g_generationSequence;
				g_generations[p_entity] = generation;
				GeometryService::Get().RequestFeatureTessellation(
					handle, static_cast<uint64_t>(p_entity.getId()), generation);
				return;
			}
			// Only an OCCT shape handle is captured (reference-counted), not a TopoShape copy;
			// it also keeps the geometry alive if the Feature is replaced or deleted meanwhile.
			TopoDS_Shape shape;
			// A preview/annotation entity has no FeatureManager row; its loose shape is
			// the only one it has.
			auto* const presentation = TopoShapePresentation::Instance().Find(p_entity);
			if (presentation == nullptr) {
				return;
			}
			shape = presentation->GetTopoShape().getShape();
			const uint64_t generation = ++g_generationSequence;
			g_generations[p_entity] = generation;
			GeometryService::Get().RequestTessellation(
				std::move(shape), static_cast<uint64_t>(p_entity.getId()), generation);
		}
	}

	namespace FeatureEntity
	{
		namespace
		{
			/** Runs on the geometry thread: the snapshot is a complete value copy of the
			 * feature's parameter model, applied to the store under its own mutex. No scene
			 * or UI state is touched here. */
			void OnFeatureSnapshot(
				void*, FeatureParameters::FeatureSnapshot p_snapshot)
			{
				FeatureSnapshotStore::Get().Apply(std::move(p_snapshot));
			}
		}

		void Initialize()
		{
			GeometryService::Get().SetFeatureCommitHandler(&OnFeatureCommitted, nullptr);
			GeometryService::Get().SetFeatureSnapshotHandler(&OnFeatureSnapshot, nullptr);
			GeometryService::Get().SetTessellationHandler(
				&OnGeometryTessellationReady, nullptr);
		}

		CommitToken PrepareCommit(FeatureRef p_feature)
		{
			SceneLock lock;
			const ::Ecs::Entity entity = EntityOf(p_feature);
			if (entity.isNull())
			{
				return {};
			}
			CommitToken token;
			token.entityTag = static_cast<uint64_t>(entity.getId());
			token.generation = ++g_generationSequence;
			g_generations[entity] = token.generation;
			return token;
		}

		uint64_t ReserveGeneration()
		{
			SceneLock lock;
			return ++g_generationSequence;
		}

		void PreviewFeature(FeatureRef p_feature, ::Ecs::Entity p_previewEntity)
		{
			if (!p_feature || p_previewEntity.isNull())
			{
				return;
			}
			uint64_t generation = 0;
			{
				SceneLock lock;
				generation = ReserveGeneration();
				// The tessellation apply job receives this generation; recording it here
				// makes the job accept this preview and drop any older one.
				g_generations[p_previewEntity] = generation;
			}
			GeometryService& geometry = GeometryService::Get();
			FeatureSnapshotStore::Get().NotePending(p_feature.GetGeometryHandle());
			const GeometryResultHandle preview
				= geometry.ExecuteFeaturePreview(p_feature.GetGeometryHandle());
			geometry.RequestTessellation(
				preview,
				static_cast<uint64_t>(p_previewEntity.getId()),
				generation);
			geometry.ReleaseResult(preview);
		}

		void RequestDiscretization(FeatureRef p_feature)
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
