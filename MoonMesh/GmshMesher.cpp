#include "GmshMesher.h"

#include <gmsh.h>

#include <cmath>
#include <limits>
#include <mutex>
#include <unordered_map>
#include <utility>

namespace MOON::Mesh
{

namespace
{

std::mutex& GmshMutex()
{
    static std::mutex mutex;
    return mutex;
}

/// Gmsh's API is process-global; initialize once and finalize at process exit.
struct GmshLifetime
{
    GmshLifetime()
    {
        // No system gmshrc/gmsh-options files and no embedded Gmsh application.
        gmsh::initialize(0, nullptr, false, false);
    }

    ~GmshLifetime()
    {
        if (!gmsh::isInitialized()) {
            return;
        }
        try {
            gmsh::finalize();
        }
        catch (...) {
        }
    }
};

GmshLifetime& Runtime()
{
    static GmshLifetime runtime;
    return runtime;
}

GmshMeshResult Failure(std::string message)
{
    GmshMeshResult result;
    result.error = std::move(message);
    return result;
}

}  // namespace

GmshMeshResult GmshMesher::GenerateTetrahedral(
    const TopoDS_Shape& shape,
    const GmshMeshOptions& options)
{
    if (shape.IsNull()) {
        return Failure("GmshMesher: input shape is null.");
    }
    if (!std::isfinite(options.maxElementSize) || options.maxElementSize <= 0.0) {
        return Failure("GmshMesher: maxElementSize must be a finite positive number.");
    }
    if (!std::isfinite(options.minElementSize) || options.minElementSize < 0.0) {
        return Failure("GmshMesher: minElementSize must be >= 0.");
    }
    if (options.minElementSize > options.maxElementSize) {
        return Failure("GmshMesher: minElementSize must not exceed maxElementSize.");
    }
    if (options.order != 1 && options.order != 2) {
        return Failure("GmshMesher: order must be 1 or 2.");
    }
    if (options.curvatureElementsPerCircle < 0) {
        return Failure("GmshMesher: curvatureElementsPerCircle must be >= 0.");
    }

    std::lock_guard<std::mutex> lock(GmshMutex());

    try {
        (void)Runtime();

        // Start every call from a clean project: models, meshes and options set below
        // must not leak into the next call.
        gmsh::option::setNumber("General.Terminal", options.verbose ? 1.0 : 0.0);
        gmsh::clear();
        gmsh::option::setNumber("General.AbortOnError", 2.0);
        gmsh::option::setNumber("Mesh.MeshSizeMax", options.maxElementSize);
        gmsh::option::setNumber("Mesh.MeshSizeMin", options.minElementSize);
        gmsh::option::setNumber(
            "Mesh.MeshSizeFromCurvature",
            static_cast<double>(options.curvatureElementsPerCircle));
        gmsh::option::setNumber("Mesh.ElementOrder", 1.0);
        gmsh::model::add("moon_mesh");

        // Direct hand-off of Moon's TopoDS_Shape; Gmsh copies the geometry into its
        // own model during the call. Safe only because gmsh.dll was built against
        // the same OCC 7.9.3 (see Extern/gmsh/README.md).
        gmsh::vectorpair imported;
        gmsh::model::occ::importShapesNativePointer(&shape, imported, true);
        gmsh::model::occ::synchronize();

        gmsh::vectorpair volumes;
        gmsh::model::getEntities(volumes, 3);
        if (volumes.empty()) {
            gmsh::clear();
            return Failure(
                "GmshMesher: the shape contains no solid (3D) entity; "
                "tetrahedral volume meshing needs a closed solid.");
        }

        gmsh::model::mesh::generate(3);
        if (options.order == 2) {
            gmsh::model::mesh::setOrder(2);
        }

        std::vector<std::size_t> nodeTags;
        std::vector<double> coordinates;
        std::vector<double> parametricCoordinates;
        gmsh::model::mesh::getNodes(
            nodeTags, coordinates, parametricCoordinates, -1, -1, false, false);
        if (nodeTags.empty() || coordinates.size() != nodeTags.size() * 3) {
            return Failure("GmshMesher: Gmsh returned no node coordinates.");
        }
        if (nodeTags.size() > std::numeric_limits<std::uint32_t>::max()) {
            return Failure("GmshMesher: the mesh has more nodes than uint32 can index.");
        }

        // Gmsh element type codes: 4 = 4-node tetrahedron, 11 = 10-node quadratic
        // tetrahedron. Only tetrahedra are requested, so any other element types
        // (surface triangles, etc.) are intentionally ignored.
        const int elementType = options.order == 2 ? 11 : 4;
        const std::size_t nodesPerTetrahedron = options.order == 2 ? 10 : 4;
        std::vector<std::size_t> elementTags;
        std::vector<std::size_t> elementNodes;
        gmsh::model::mesh::getElementsByType(elementType, elementTags, elementNodes);
        if (elementTags.empty()) {
            return Failure("GmshMesher: Gmsh generated no tetrahedral elements.");
        }
        if (elementNodes.size() != elementTags.size() * nodesPerTetrahedron) {
            return Failure("GmshMesher: unexpected tetrahedron connectivity size from Gmsh.");
        }

        // Gmsh node tags are strictly positive but not guaranteed to be contiguous or
        // zero-based: map them to dense indices into nodeCoordinates.
        std::unordered_map<std::size_t, std::uint32_t> indexByTag;
        indexByTag.reserve(nodeTags.size() * 2);
        for (std::size_t i = 0; i < nodeTags.size(); ++i) {
            indexByTag.emplace(nodeTags[i], static_cast<std::uint32_t>(i));
        }

        std::vector<std::uint32_t> connectivity;
        connectivity.reserve(elementNodes.size());
        for (const std::size_t nodeTag : elementNodes) {
            const auto found = indexByTag.find(nodeTag);
            if (found == indexByTag.end()) {
                return Failure("GmshMesher: tetrahedron refers to a node that Gmsh did not return.");
            }
            connectivity.push_back(found->second);
        }

        TetrahedralMesh mesh;
        mesh.order = options.order;
        mesh.nodeCoordinates = std::move(coordinates);
        mesh.connectivity = std::move(connectivity);

        GmshMeshResult result;
        result.success = true;
        result.mesh = std::move(mesh);
        return result;
    }
    catch (const std::exception& exception) {
        try {
            gmsh::clear();
        }
        catch (...) {
        }
        return Failure(std::string("GmshMesher: Gmsh failed: ") + exception.what());
    }
    catch (...) {
        try {
            gmsh::clear();
        }
        catch (...) {
        }
        return Failure("GmshMesher: Gmsh failed with an unknown error.");
    }
}

}  // namespace MOON::Mesh
