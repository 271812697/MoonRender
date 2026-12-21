#pragma once

#include <TopoDS_Shape.hxx>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace MOON::Mesh
{

/// Options shared by GenerateTetrahedral / GenerateSurface / GenerateCurve.
struct GmshMeshOptions
{
    /// Target maximum element size, in the model's length unit (e.g. mm). Must be > 0.
    double maxElementSize = 1.0;
    /// Minimum element size; <= 0 leaves it to Gmsh (default 0).
    double minElementSize = 0.0;
    /// > 0: ask Gmsh for about this many elements around a full circle
    /// (Mesh.MeshSizeFromCurvature); 0 disables curvature-based refinement.
    int curvatureElementsPerCircle = 0;
    /// 1 = first order (4-node tet / 3-node triangle / 2-node line),
    /// 2 = second order (10-node tet / 6-node triangle / 3-node line).
    int order = 1;
    /// Gmsh "Mesh.Algorithm" for 2D surfaces. Supported by this build:
    /// 1 = MeshAdapt, 2 = Automatic, 5 = Delaunay, 6 = Frontal-Delaunay (Gmsh default).
    int algorithm2D = 6;
    /// Gmsh "Mesh.Algorithm3D" for volumes: 1 = Delaunay (Gmsh default), 10 = HXT.
    int algorithm3D = 1;
    /// Gmsh "Mesh.Optimize": run Gmsh's default mesh optimizer (default true).
    bool optimize = true;
    /// Gmsh "Mesh.Smoothing": number of smoothing steps used by the optimizer.
    int smoothingSteps = 1;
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

/// Unstructured triangular surface mesh produced from a face/shell shape.
struct GmshSurfaceMesh
{
    /// Interleaved x, y, z; size == nodeCount() * 3. Same length unit as the input shape.
    std::vector<double> nodeCoordinates;
    /// 0-based indices into nodeCoordinates. 3 indices per triangle for order 1, 6 for
    /// order 2 (Gmsh's triangle node ordering: corners first, then edge midpoints).
    std::vector<std::uint32_t> connectivity;
    int order = 1;

    std::size_t nodeCount() const
    {
        return nodeCoordinates.size() / 3;
    }

    std::size_t nodesPerTriangle() const
    {
        return order == 2 ? 6 : 3;
    }

    std::size_t triangleCount() const
    {
        return connectivity.size() / nodesPerTriangle();
    }

    bool empty() const
    {
        return connectivity.empty();
    }
};

struct GmshSurfaceMeshResult
{
    bool success = false;
    std::string error;
    GmshSurfaceMesh mesh;

    explicit operator bool() const
    {
        return success;
    }
};

/// Unstructured line mesh produced from an edge/wire shape.
struct GmshCurveMesh
{
    /// Interleaved x, y, z; size == nodeCount() * 3. Same length unit as the input shape.
    std::vector<double> nodeCoordinates;
    /// 0-based indices into nodeCoordinates. 2 indices per line segment for order 1, 3 for
    /// order 2 (Gmsh's line node ordering: endpoints first, then the midpoint).
    std::vector<std::uint32_t> connectivity;
    int order = 1;

    std::size_t nodeCount() const
    {
        return nodeCoordinates.size() / 3;
    }

    std::size_t nodesPerSegment() const
    {
        return order == 2 ? 3 : 2;
    }

    std::size_t segmentCount() const
    {
        return connectivity.size() / nodesPerSegment();
    }

    bool empty() const
    {
        return connectivity.empty();
    }
};

struct GmshCurveMeshResult
{
    bool success = false;
    std::string error;
    GmshCurveMesh mesh;

    explicit operator bool() const
    {
        return success;
    }
};

/// Thin wrapper around the vendored Gmsh library (Extern/gmsh).
/// - The input shape is handed straight to Gmsh's OCC kernel via
///   gmsh::model::occ::importShapesNativePointer (no temporary files).
/// - GenerateTetrahedral: 3D tetrahedra for the solid(s) in `shape`.
/// - GenerateSurface: 2D triangles for the face(s)/shell(s) in `shape`.
/// - GenerateCurve: 1D line segments for the edge(s)/wire(s) in `shape`.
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

    /// Generates surface triangles from a face/shell shape (or a compound of them).
    static GmshSurfaceMeshResult GenerateSurface(
        const TopoDS_Shape& shape,
        const GmshMeshOptions& options = {});

    /// Generates line segments from an edge/wire shape (or a compound of them).
    static GmshCurveMeshResult GenerateCurve(
        const TopoDS_Shape& shape,
        const GmshMeshOptions& options = {});
};

}  // namespace MOON::Mesh
