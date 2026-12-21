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

/// Untyped result shared by the 1D/2D/3D entry points. The public results only
/// differ in the semantic names of their element list.
struct RawMesh
{
    bool success = false;
    std::string error;
    std::vector<double> nodeCoordinates;
    std::vector<std::uint32_t> connectivity;
    int order = 1;
};

RawMesh Failure(std::string message)
{
    RawMesh result;
    result.error = std::move(message);
    return result;
}

const char* MissingEntityMessage(int dimension)
{
    switch (dimension) {
    case 1:
        return "GmshMesher: the shape contains no curve (1D) entity; "
               "line meshing needs an edge or wire.";
    case 2:
        return "GmshMesher: the shape contains no surface (2D) entity; "
               "surface meshing needs a face or shell.";
    default:
        return "GmshMesher: the shape contains no solid (3D) entity; "
               "tetrahedral volume meshing needs a closed solid.";
    }
}

const char* EmptyElementMessage(int dimension)
{
    switch (dimension) {
    case 1:
        return "GmshMesher: Gmsh generated no line elements.";
    case 2:
        return "GmshMesher: Gmsh generated no triangular elements.";
    default:
        return "GmshMesher: Gmsh generated no tetrahedral elements.";
    }
}

/// Runs Gmsh for `dimension` and extracts its cells as dense connectivity.
/// Gmsh element type codes:
///   1  = 2-node line,          8  = 3-node quadratic line
///   2  = 3-node triangle,      9  = 6-node quadratic triangle
///   4  = 4-node tetrahedron,   11 = 10-node quadratic tetrahedron
RawMesh GenerateElements(
    const TopoDS_Shape& shape,
    const GmshMeshOptions& options,
    int dimension)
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
    if (options.algorithm2D != 1 && options.algorithm2D != 2
        && options.algorithm2D != 5 && options.algorithm2D != 6) {
        return Failure("GmshMesher: algorithm2D must be 1 (MeshAdapt), 2 (Automatic), "
                       "5 (Delaunay) or 6 (Frontal-Delaunay).");
    }
    if (options.algorithm3D != 1 && options.algorithm3D != 10) {
        return Failure("GmshMesher: algorithm3D must be 1 (Delaunay) or 10 (HXT).");
    }
    if (options.smoothingSteps < 0) {
        return Failure("GmshMesher: smoothingSteps must be >= 0.");
    }

    int elementType = 0;
    std::size_t nodesPerElement = 0;
    if (dimension == 3) {
        elementType = options.order == 2 ? 11 : 4;
        nodesPerElement = options.order == 2 ? 10 : 4;
    }
    else if (dimension == 2) {
        elementType = options.order == 2 ? 9 : 2;
        nodesPerElement = options.order == 2 ? 6 : 3;
    }
    else {
        elementType = options.order == 2 ? 8 : 1;
        nodesPerElement = options.order == 2 ? 3 : 2;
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
        gmsh::option::setNumber("Mesh.Algorithm", options.algorithm2D);
        gmsh::option::setNumber("Mesh.Algorithm3D", options.algorithm3D);
        gmsh::option::setNumber("Mesh.Optimize", options.optimize ? 1.0 : 0.0);
        gmsh::option::setNumber("Mesh.Smoothing", options.smoothingSteps);
        gmsh::model::add("moon_mesh");

        // Direct hand-off of Moon's TopoDS_Shape; Gmsh copies the geometry into its
        // own model during the call. Safe only because gmsh.dll was built against
        // the same OCC 7.9.3 (see Extern/gmsh/README.md).
        gmsh::vectorpair imported;
        gmsh::model::occ::importShapesNativePointer(&shape, imported, true);
        gmsh::model::occ::synchronize();

        gmsh::vectorpair entities;
        gmsh::model::getEntities(entities, dimension);
        if (entities.empty()) {
            gmsh::clear();
            return Failure(MissingEntityMessage(dimension));
        }

        gmsh::model::mesh::generate(dimension);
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

        std::vector<std::size_t> elementTags;
        std::vector<std::size_t> elementNodes;
        gmsh::model::mesh::getElementsByType(elementType, elementTags, elementNodes);
        if (elementTags.empty()) {
            return Failure(EmptyElementMessage(dimension));
        }
        if (elementNodes.size() != elementTags.size() * nodesPerElement) {
            return Failure("GmshMesher: unexpected element connectivity size from Gmsh.");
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
                return Failure("GmshMesher: an element refers to a node that Gmsh did not return.");
            }
            connectivity.push_back(found->second);
        }

        RawMesh mesh;
        mesh.success = true;
        mesh.order = options.order;
        mesh.nodeCoordinates = std::move(coordinates);
        mesh.connectivity = std::move(connectivity);
        return mesh;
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

}  // namespace

GmshMeshResult GmshMesher::GenerateTetrahedral(
    const TopoDS_Shape& shape,
    const GmshMeshOptions& options)
{
    RawMesh raw = GenerateElements(shape, options, 3);
    GmshMeshResult result;
    if (!raw.success) {
        result.error = std::move(raw.error);
        return result;
    }
    result.success = true;
    result.mesh.order = raw.order;
    result.mesh.nodeCoordinates = std::move(raw.nodeCoordinates);
    result.mesh.connectivity = std::move(raw.connectivity);
    return result;
}

GmshSurfaceMeshResult GmshMesher::GenerateSurface(
    const TopoDS_Shape& shape,
    const GmshMeshOptions& options)
{
    RawMesh raw = GenerateElements(shape, options, 2);
    GmshSurfaceMeshResult result;
    if (!raw.success) {
        result.error = std::move(raw.error);
        return result;
    }
    result.success = true;
    result.mesh.order = raw.order;
    result.mesh.nodeCoordinates = std::move(raw.nodeCoordinates);
    result.mesh.connectivity = std::move(raw.connectivity);
    return result;
}

GmshCurveMeshResult GmshMesher::GenerateCurve(
    const TopoDS_Shape& shape,
    const GmshMeshOptions& options)
{
    RawMesh raw = GenerateElements(shape, options, 1);
    GmshCurveMeshResult result;
    if (!raw.success) {
        result.error = std::move(raw.error);
        return result;
    }
    result.success = true;
    result.mesh.order = raw.order;
    result.mesh.nodeCoordinates = std::move(raw.nodeCoordinates);
    result.mesh.connectivity = std::move(raw.connectivity);
    return result;
}

}  // namespace MOON::Mesh
