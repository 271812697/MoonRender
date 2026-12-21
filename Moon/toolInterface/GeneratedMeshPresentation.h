#pragma once

#include <Ecs/Entity.h>

#include <string>

namespace Core { class Engine; }
namespace Ecs { class Scene; }

namespace MOON::Mesh
{
	struct GmshMeshResult;
	struct GmshSurfaceMeshResult;
	struct GmshCurveMeshResult;
}

/**
 * Tool-interface bridge between the mesher (MoonMesh) and the rendering ECS. It is not an ECS
 * component: it lives in Moon/toolInterface, not in core/component.
 */
namespace MOON::GeneratedMeshPresentation
{
	/** Tags of the scene entities that stand for generated Gmsh meshes (one entity per command
	 * run). The tree view keys its row icon and delete handling on these. */
	inline constexpr const char* kVolumeTag = "GmshVolumeMesh";
	inline constexpr const char* kSurfaceTag = "GmshSurfaceMesh";
	inline constexpr const char* kCurveTag = "GmshCurveMesh";

	bool IsMeshEntityTag(const std::string& p_tag);

	/** Creates a scene entity with a renderable Model for the generated mesh and queues its
	 * TreeView row. Geometry is already in world coordinates (the caller resolved selected
	 * sub-shapes through Feature::getWorldTopoShape), so the entity stays at identity.
	 *
	 * Display:
	 *   volume  - every unique tetrahedral edge as a line mesh;
	 *   surface - flat-shaded triangles + their edge wireframe (two meshes in one Model);
	 *   curve   - the generated line segments.
	 *
	 * Returns the new entity, or a null entity when the mesh is empty or a material is missing. */
	::Ecs::Entity CreateVolumeEntity(
		::Core::Engine& p_engine,
		::Ecs::Scene& p_scene,
		const std::string& p_name,
		const Mesh::GmshMeshResult& p_mesh);

	::Ecs::Entity CreateSurfaceEntity(
		::Core::Engine& p_engine,
		::Ecs::Scene& p_scene,
		const std::string& p_name,
		const Mesh::GmshSurfaceMeshResult& p_mesh);

	::Ecs::Entity CreateCurveEntity(
		::Core::Engine& p_engine,
		::Ecs::Scene& p_scene,
		const std::string& p_name,
		const Mesh::GmshCurveMeshResult& p_mesh);

	/** Deletes the CPU Model (and through it the display meshes) an entity carries. Call before
	 * the entity's renderable row is destroyed; the GPU buffers are released through the
	 * deferred resource handles Mesh already owns. */
	void DestroyMeshModel(::Ecs::Scene& p_scene, ::Ecs::Entity p_entity);
}
