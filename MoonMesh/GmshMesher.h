#pragma once

#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace MOON::Mesh
{

/// Options for GmshMesher::GenerateTetrahedral.
struct GmshMeshOptions
{
    /// Target maximum element size, in the model's length unit (e.g. mm). Must be > 0.
    double maxElementSize = 1.0;
    /// Minimum element size; <= 0 leaves it to Gmsh (default 0).
    double minElementSize = 0.0;
    /// > 0: ask Gmsh for about this many elements around a full circle
    /// (Mesh.MeshSizeFromCurvature); 0 disables curvature-based refinement.
    int curvatureElementsPerCircle = 0;
    /// 1 = linear 4-node tetrahedra, 2 = quadratic 10-node tetrahedra.
    int order = 1;
    /// Let Gmsh print its log to the terminal.
    bool verbose = false;
};

/// Unstructured tetrahedral volume mesh. Coordinates and connectivity are copied out
/// of Gmsh; no Gmsh state is referenced after GenerateTetrahedral returns.
struct TetrahedralMesh
{
    /// Interleaved x, y, z; size == nodeCount() * 3. Same length unit as the input shape.
    std::vector<double> nodeCoordinates;
    /// 0-based indices into nodeCoordinates. 4 indices per tetrahedron for order 1,
    /// 10 for order 2 (Gmsh's tetrahedron node ordering: corners first, then
    /// mid-edge nodes). Size == tetrahedronCount() * nodesPerTetrahedron().
    std::vector<std::uint32_t> connectivity;
    int order = 1;

    std::size_t nodeCount() const
    {
        return nodeCoordinates.size() / 3;
    }

    std::size_t nodesPerTetrahedron() const
    {
        return order == 2 ? 10 : 4;
    }

    std::size_t tetrahedronCount() const
    {
        return connectivity.size() / nodesPerTetrahedron();
    }

    bool empty() const
    {
        return connectivity.empty();
    }
};

struct GmshMeshResult
{
    bool success = false;
    std::string error;
    TetrahedralMesh mesh;

    explicit operator bool() const
    {
        return success;
    }
};

/// Thin wrapper around the vendored Gmsh library (Extern/gmsh).
/// - The input shape is handed straight to Gmsh's OCC kernel via
///   gmsh::model::occ::importShapesNativePointer (no temporary files).
/// - Generates an unstructured 3D tetrahedral mesh for the solid(s) in `shape`.
/// - Gmsh owns process-wide state and is not re-entrant: calls are serialized with
///   an internal mutex. The wrapper owns gmsh::initialize()/finalize(); do not
///   initialize Gmsh elsewhere in the same process.
/// - Never throws for bad input or meshing failures; check GmshMeshResult::success.
class GmshMesher
{
public:
    static GmshMeshResult GenerateTetrahedral(
        const TopoDS_Shape& shape,
        const GmshMeshOptions& options = {});
};

}  // namespace MOON::Mesh
