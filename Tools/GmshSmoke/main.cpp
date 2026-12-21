// Runtime smoke test for the Gmsh + MoonMesh integration.
// Builds OCC geometry in-process and hands native TopoDS_Shape objects straight to
// Gmsh (gmsh::model::occ::importShapesNativePointer), then checks the tetrahedral,
// triangular surface and line meshes.

#include "GmshMesher.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRep_Builder.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <GProp_GProps.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Shape.hxx>
#include <gp_Ax2.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>

#include <array>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using MOON::Mesh::GmshMeshOptions;
using MOON::Mesh::GmshMeshResult;
using MOON::Mesh::GmshMesher;
using MOON::Mesh::GmshCurveMesh;
using MOON::Mesh::GmshCurveMeshResult;
using MOON::Mesh::GmshSurfaceMesh;
using MOON::Mesh::GmshSurfaceMeshResult;
using MOON::Mesh::TetrahedralMesh;

namespace
{

int g_failures = 0;

void Check(bool condition, const std::string& what)
{
    std::cout << (condition ? "  [PASS] " : "  [FAIL] ") << what << '\n';
    if (!condition) {
        ++g_failures;
    }
}

double ShapeVolume(const TopoDS_Shape& shape)
{
    GProp_GProps properties;
    BRepGProp::VolumeProperties(shape, properties);
    return properties.Mass();
}

/// Signed volume of the corner tetrahedra. Gmsh lists the four corners first for
/// both the 4-node and the 10-node tetrahedron.
double MeshVolume(const TetrahedralMesh& mesh)
{
    const std::size_t nodesPerTetrahedron = mesh.nodesPerTetrahedron();
    const double* coordinates = mesh.nodeCoordinates.data();
    double total = 0.0;
    for (std::size_t i = 0; i < mesh.tetrahedronCount(); ++i) {
        const std::uint32_t* corners = &mesh.connectivity[i * nodesPerTetrahedron];
        const double* p0 = coordinates + static_cast<std::size_t>(corners[0]) * 3;
        const double* p1 = coordinates + static_cast<std::size_t>(corners[1]) * 3;
        const double* p2 = coordinates + static_cast<std::size_t>(corners[2]) * 3;
        const double* p3 = coordinates + static_cast<std::size_t>(corners[3]) * 3;
        const double ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
        const double bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
        const double cx = p3[0] - p0[0], cy = p3[1] - p0[1], cz = p3[2] - p0[2];
        total += (ax * (by * cz - bz * cy)
                - ay * (bx * cz - bz * cx)
                + az * (bx * cy - by * cx)) / 6.0;
    }
    return total;
}

int NegativeTetrahedra(const TetrahedralMesh& mesh)
{
    const std::size_t nodesPerTetrahedron = mesh.nodesPerTetrahedron();
    const double* coordinates = mesh.nodeCoordinates.data();
    int negative = 0;
    for (std::size_t i = 0; i < mesh.tetrahedronCount(); ++i) {
        const std::uint32_t* corners = &mesh.connectivity[i * nodesPerTetrahedron];
        const double* p0 = coordinates + static_cast<std::size_t>(corners[0]) * 3;
        const double* p1 = coordinates + static_cast<std::size_t>(corners[1]) * 3;
        const double* p2 = coordinates + static_cast<std::size_t>(corners[2]) * 3;
        const double* p3 = coordinates + static_cast<std::size_t>(corners[3]) * 3;
        const double ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
        const double bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
        const double cx = p3[0] - p0[0], cy = p3[1] - p0[1], cz = p3[2] - p0[2];
        const double volume = (ax * (by * cz - bz * cy)
                            - ay * (bx * cz - bz * cx)
                            + az * (bx * cy - by * cx)) / 6.0;
        if (volume <= 0.0) {
            ++negative;
        }
    }
    return negative;
}

bool ConnectivityValid(const TetrahedralMesh& mesh)
{
    const std::size_t nodesPerTetrahedron = mesh.nodesPerTetrahedron();
    if (nodesPerTetrahedron == 0 || mesh.connectivity.size() % nodesPerTetrahedron != 0) {
        return false;
    }
    if (mesh.nodeCoordinates.size() != mesh.nodeCount() * 3) {
        return false;
    }
    const std::size_t nodeCount = mesh.nodeCount();
    for (const std::uint32_t index : mesh.connectivity) {
        if (index >= nodeCount) {
            return false;
        }
    }
    return true;
}

void ReportAndCheckVolume(
    const std::string& name,
    const GmshMeshResult& result,
    double expectedVolume,
    double relativeTolerance)
{
    if (!result.success) {
        Check(false, name + ": meshing succeeded (error: " + result.error + ")");
        return;
    }
    const TetrahedralMesh& mesh = result.mesh;
    std::cout << "  " << name << ": " << mesh.nodeCount() << " nodes, "
              << mesh.tetrahedronCount() << " tetrahedra (order " << mesh.order << ")\n";
    Check(ConnectivityValid(mesh), name + ": connectivity indices are in range");

    const double meshVolume = MeshVolume(mesh);
    const double relativeError = std::abs(meshVolume - expectedVolume) / expectedVolume;
    std::cout << std::fixed << std::setprecision(6)
              << "  " << name << ": BRep volume " << expectedVolume
              << ", mesh volume " << meshVolume
              << ", relative error " << relativeError << '\n' << std::defaultfloat;
    Check(meshVolume > 0.0, name + ": mesh volume is positive");
    Check(NegativeTetrahedra(mesh) == 0, name + ": all tetrahedra have positive volume");
    Check(relativeError < relativeTolerance,
          name + ": mesh volume matches the BRep volume (tolerance "
              + std::to_string(relativeTolerance) + ")");
}

double ShapeArea(const TopoDS_Shape& shape)
{
    GProp_GProps properties;
    BRepGProp::SurfaceProperties(shape, properties);
    return properties.Mass();
}

double ShapeLength(const TopoDS_Shape& shape)
{
    GProp_GProps properties;
    BRepGProp::LinearProperties(shape, properties);
    return properties.Mass();
}

/// Sum of the unique edges' lengths (BRepGProp::LinearProperties on a solid counts each
/// shared edge once per adjacent face).
double UniqueEdgeLength(const TopoDS_Shape& shape)
{
    TopTools_IndexedMapOfShape edges;
    TopExp::MapShapes(shape, TopAbs_EDGE, edges);
    double total = 0.0;
    for (int i = 1; i <= edges.Extent(); ++i) {
        total += ShapeLength(edges(i));
    }
    return total;
}

double MeshArea(const GmshSurfaceMesh& mesh)
{
    const std::size_t nodesPerTriangle = mesh.nodesPerTriangle();
    const double* coordinates = mesh.nodeCoordinates.data();
    double total = 0.0;
    for (std::size_t i = 0; i < mesh.triangleCount(); ++i) {
        const std::uint32_t* corners = &mesh.connectivity[i * nodesPerTriangle];
        const double* p0 = coordinates + static_cast<std::size_t>(corners[0]) * 3;
        const double* p1 = coordinates + static_cast<std::size_t>(corners[1]) * 3;
        const double* p2 = coordinates + static_cast<std::size_t>(corners[2]) * 3;
        const double ax = p1[0] - p0[0], ay = p1[1] - p0[1], az = p1[2] - p0[2];
        const double bx = p2[0] - p0[0], by = p2[1] - p0[1], bz = p2[2] - p0[2];
        const double cx = ay * bz - az * by;
        const double cy = az * bx - ax * bz;
        const double cz = ax * by - ay * bx;
        total += 0.5 * std::sqrt(cx * cx + cy * cy + cz * cz);
    }
    return total;
}

double PolylineLength(const GmshCurveMesh& mesh)
{
    const std::size_t nodesPerSegment = mesh.nodesPerSegment();
    const double* coordinates = mesh.nodeCoordinates.data();
    double total = 0.0;
    for (std::size_t i = 0; i < mesh.segmentCount(); ++i) {
        const std::uint32_t* ends = &mesh.connectivity[i * nodesPerSegment];
        const double* p0 = coordinates + static_cast<std::size_t>(ends[0]) * 3;
        const double* p1 = coordinates + static_cast<std::size_t>(ends[1]) * 3;
        const double dx = p1[0] - p0[0], dy = p1[1] - p0[1], dz = p1[2] - p0[2];
        total += std::sqrt(dx * dx + dy * dy + dz * dz);
    }
    return total;
}

bool IndexedConnectivityValid(
    const std::vector<double>& nodeCoordinates,
    const std::vector<std::uint32_t>& connectivity,
    std::size_t nodesPerElement)
{
    if (nodesPerElement == 0 || connectivity.size() % nodesPerElement != 0
        || nodeCoordinates.size() % 3 != 0) {
        return false;
    }
    const std::size_t nodeCount = nodeCoordinates.size() / 3;
    for (const std::uint32_t index : connectivity) {
        if (index >= nodeCount) {
            return false;
        }
    }
    return true;
}

}  // namespace

int main()
{
    std::cout << "GmshSmoke: native TopoDS_Shape -> Gmsh -> tetrahedral mesh\n";

    // ------------------------------------------------------------------ linear box
    const TopoDS_Shape box =
        BRepPrimAPI_MakeBox(gp_Pnt(0.0, 0.0, 0.0), 20.0, 12.0, 8.0).Shape();
    const double boxVolume = ShapeVolume(box);
    std::cout << "\n[1] Linear tetrahedra on a box\n";
    GmshMeshOptions boxOptions;
    boxOptions.maxElementSize = 4.0;
    const GmshMeshResult boxResult = GmshMesher::GenerateTetrahedral(box, boxOptions);
    ReportAndCheckVolume("box/order1", boxResult, boxVolume, 1e-6);
    if (boxResult.success) {
        Check(boxResult.mesh.order == 1, "box/order1: result reports order 1");
        Check(boxResult.mesh.nodesPerTetrahedron() == 4, "box/order1: 4 nodes per tetrahedron");
        Check(boxResult.mesh.nodeCount() > 0 && boxResult.mesh.tetrahedronCount() > 0,
              "box/order1: mesh is not empty");
    }

    // ------------------------------------------------------- cut with a round hole
    std::cout << "\n[2] Curved cut: box minus cylinder (BREP has curved faces)\n";
    const TopoDS_Shape plate = BRepPrimAPI_MakeBox(gp_Pnt(0.0, 0.0, 0.0), 20.0, 20.0, 10.0).Shape();
    const TopoDS_Shape cylinder =
        BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(10.0, 10.0, -1.0), gp_Dir(0.0, 0.0, 1.0)), 4.0, 12.0)
            .Shape();
    BRepAlgoAPI_Cut cut(plate, cylinder);
    cut.Build();
    Check(cut.IsDone(), "cut: BRepAlgoAPI_Cut is done");
    const TopoDS_Shape cutShape = cut.Shape();
    GmshMeshOptions cutOptions;
    cutOptions.maxElementSize = 2.5;
    cutOptions.curvatureElementsPerCircle = 16;
    const GmshMeshResult cutResult = GmshMesher::GenerateTetrahedral(cutShape, cutOptions);
    ReportAndCheckVolume("cut", cutResult, ShapeVolume(cutShape), 0.02);

    // --------------------------------------------------------------------- fillet
    std::cout << "\n[3] Filleted box (single rounded edge)\n";
    const TopoDS_Shape filletBox =
        BRepPrimAPI_MakeBox(gp_Pnt(0.0, 0.0, 0.0), 30.0, 20.0, 10.0).Shape();
    BRepFilletAPI_MakeFillet fillet(filletBox);
    TopExp_Explorer edges(filletBox, TopAbs_EDGE);
    Check(edges.More(), "fillet: box has an edge");
    if (edges.More()) {
        fillet.Add(3.0, TopoDS::Edge(edges.Current()));
        fillet.Build();
        Check(fillet.IsDone(), "fillet: BRepFilletAPI_MakeFillet is done");
        const TopoDS_Shape filletedShape = fillet.Shape();
        GmshMeshOptions filletOptions;
        filletOptions.maxElementSize = 2.0;
        filletOptions.curvatureElementsPerCircle = 16;
        const GmshMeshResult filletResult =
            GmshMesher::GenerateTetrahedral(filletedShape, filletOptions);
        ReportAndCheckVolume("fillet", filletResult, ShapeVolume(filletedShape), 0.01);
    }

    // ------------------------------------------------------------- invalid inputs
    std::cout << "\n[4] Invalid inputs are rejected without poisoning later calls\n";
    {
        const TopoDS_Shape nullShape;
        const GmshMeshResult nullResult = GmshMesher::GenerateTetrahedral(nullShape, boxOptions);
        Check(!nullResult.success && !nullResult.error.empty(), "null shape is rejected with an error");

        GmshMeshOptions badSize = boxOptions;
        badSize.maxElementSize = 0.0;
        const GmshMeshResult badSizeResult = GmshMesher::GenerateTetrahedral(box, badSize);
        Check(!badSizeResult.success && badSizeResult.error.find("maxElementSize") != std::string::npos,
              "maxElementSize == 0 is rejected");

        GmshMeshOptions badOrder = boxOptions;
        badOrder.order = 3;
        const GmshMeshResult badOrderResult = GmshMesher::GenerateTetrahedral(box, badOrder);
        Check(!badOrderResult.success && badOrderResult.error.find("order") != std::string::npos,
              "order == 3 is rejected");

        TopExp_Explorer faces(box, TopAbs_FACE);
        Check(faces.More(), "open-face test: box has a face");
        if (faces.More()) {
            const TopoDS_Shape face = faces.Current();
            const GmshMeshResult faceResult = GmshMesher::GenerateTetrahedral(face, boxOptions);
            Check(!faceResult.success
                      && faceResult.error.find("no solid") != std::string::npos,
                  "open face (no 3D solid) is rejected with a clear error");
        }

        const GmshMeshResult recovery = GmshMesher::GenerateTetrahedral(box, boxOptions);
        Check(recovery.success, "a valid call succeeds after the rejected calls");
    }

    // ------------------------------------------------------------- quadratic mesh
    std::cout << "\n[5] Quadratic tetrahedra and state reset\n";
    GmshMeshOptions quadraticOptions = boxOptions;
    quadraticOptions.order = 2;
    const GmshMeshResult quadraticResult = GmshMesher::GenerateTetrahedral(box, quadraticOptions);
    ReportAndCheckVolume("box/order2", quadraticResult, boxVolume, 1e-6);
    if (quadraticResult.success) {
        Check(quadraticResult.mesh.order == 2, "box/order2: result reports order 2");
        Check(quadraticResult.mesh.nodesPerTetrahedron() == 10, "box/order2: 10 nodes per tetrahedron");
        Check(quadraticResult.mesh.connectivity.size() == quadraticResult.mesh.tetrahedronCount() * 10,
              "box/order2: connectivity is laid out as 10 nodes per tetrahedron");
    }

    const GmshMeshResult linearAgain = GmshMesher::GenerateTetrahedral(box, boxOptions);
    ReportAndCheckVolume("box/order1-again", linearAgain, boxVolume, 1e-6);
    if (linearAgain.success) {
        Check(linearAgain.mesh.order == 1, "box/order1-again: order is back to 1");
        Check(linearAgain.mesh.connectivity.size() == linearAgain.mesh.tetrahedronCount() * 4,
              "box/order1-again: connectivity is laid out as 4 nodes per tetrahedron");
    }

    // ----------------------------------------------------------- serialized threads
    std::cout << "\n[6] Concurrent calls are serialized safely\n";
    {
        std::array<GmshMeshResult, 2> threadedResults;
        std::thread first([&] { threadedResults[0] = GmshMesher::GenerateTetrahedral(box, boxOptions); });
        std::thread second([&] { threadedResults[1] = GmshMesher::GenerateTetrahedral(box, boxOptions); });
        first.join();
        second.join();
        Check(threadedResults[0].success && threadedResults[1].success,
              "two threads calling GenerateTetrahedral both succeed");
        if (threadedResults[0].success && threadedResults[1].success) {
            const double v0 = MeshVolume(threadedResults[0].mesh);
            const double v1 = MeshVolume(threadedResults[1].mesh);
            Check(std::abs(v0 - boxVolume) / boxVolume < 1e-6
                      && std::abs(v1 - boxVolume) / boxVolume < 1e-6,
                  "both threaded results have the expected volume");
        }
    }

    // -------------------------------------------------------------- surface meshes
    std::cout << "\n[7] Surface meshes: faces and compounds of faces\n";
    {
        TopExp_Explorer faceExplorer(box, TopAbs_FACE);
        Check(faceExplorer.More(), "surface: box has a face");
        if (faceExplorer.More()) {
            const TopoDS_Shape firstFace = faceExplorer.Current();
            GmshMeshOptions surfaceOptions;
            surfaceOptions.maxElementSize = 2.0;
            const GmshSurfaceMeshResult surface =
                GmshMesher::GenerateSurface(firstFace, surfaceOptions);
            Check(surface.success, "surface: triangular meshing succeeds (error: " + surface.error + ")");
            if (surface.success) {
                const GmshSurfaceMesh& mesh = surface.mesh;
                std::cout << "  surface/order1: " << mesh.nodeCount() << " nodes, "
                          << mesh.triangleCount() << " triangles\n";
                Check(IndexedConnectivityValid(mesh.nodeCoordinates, mesh.connectivity, 3),
                      "surface/order1: connectivity indices are in range");
                Check(mesh.order == 1 && mesh.nodesPerTriangle() == 3,
                      "surface/order1: 3 nodes per triangle");
                Check(mesh.triangleCount() > 0, "surface/order1: mesh is not empty");
                const double expectedArea = ShapeArea(firstFace);
                const double relativeError = std::abs(MeshArea(mesh) - expectedArea) / expectedArea;
                Check(relativeError < 1e-6,
                      "surface/order1: mesh area matches the BRep face area (tolerance 1e-6)");
            }

            GmshMeshOptions quadraticSurfaceOptions = surfaceOptions;
            quadraticSurfaceOptions.order = 2;
            const GmshSurfaceMeshResult quadraticSurface =
                GmshMesher::GenerateSurface(firstFace, quadraticSurfaceOptions);
            Check(quadraticSurface.success,
                  "surface/order2: quadratic surface meshing succeeds (error: "
                      + quadraticSurface.error + ")");
            if (quadraticSurface.success) {
                Check(quadraticSurface.mesh.order == 2 && quadraticSurface.mesh.nodesPerTriangle() == 6,
                      "surface/order2: 6 nodes per triangle");
                Check(quadraticSurface.mesh.connectivity.size()
                          == quadraticSurface.mesh.triangleCount() * 6,
                      "surface/order2: connectivity is laid out as 6 nodes per triangle");
            }

            TopoDS_Compound twoFaces;
            BRep_Builder builder;
            builder.MakeCompound(twoFaces);
            TopExp_Explorer compoundFaces(box, TopAbs_FACE);
            int addedFaces = 0;
            double expectedCompoundArea = 0.0;
            while (compoundFaces.More() && addedFaces < 2) {
                builder.Add(twoFaces, compoundFaces.Current());
                expectedCompoundArea += ShapeArea(compoundFaces.Current());
                ++addedFaces;
                compoundFaces.Next();
            }
            Check(addedFaces == 2, "surface/compound: two faces collected");
            if (addedFaces == 2) {
                const GmshSurfaceMeshResult compoundSurface =
                    GmshMesher::GenerateSurface(twoFaces, surfaceOptions);
                Check(compoundSurface.success,
                      "surface/compound: meshing a TopoDS_Compound of two faces succeeds (error: "
                          + compoundSurface.error + ")");
                if (compoundSurface.success) {
                    const double relativeError =
                        std::abs(MeshArea(compoundSurface.mesh) - expectedCompoundArea)
                        / expectedCompoundArea;
                    Check(relativeError < 1e-6,
                          "surface/compound: mesh area matches both faces (tolerance 1e-6)");
                }
            }

            // Gmsh meshes the boundary curves of a higher-dimensional shape, so a face can
            // feed the line command as well (the face's edges); the solid feeds both the
            // surface and line commands with its boundary faces / boundary edges.
            GmshMeshOptions boundaryOptions;
            boundaryOptions.maxElementSize = 1.5;
            const GmshCurveMeshResult faceBoundary =
                GmshMesher::GenerateCurve(firstFace, boundaryOptions);
            Check(faceBoundary.success && faceBoundary.mesh.segmentCount() > 0,
                  "surface: GenerateCurve on a face meshes its boundary edges (error: "
                      + faceBoundary.error + ")");

            const GmshSurfaceMeshResult wholeSurface =
                GmshMesher::GenerateSurface(box, surfaceOptions);
            Check(wholeSurface.success,
                  "surface/solid: GenerateSurface on a solid meshes all boundary faces (error: "
                      + wholeSurface.error + ")");
            if (wholeSurface.success) {
                const double expectedArea = ShapeArea(box);
                const double relativeError = std::abs(MeshArea(wholeSurface.mesh) - expectedArea) / expectedArea;
                Check(relativeError < 1e-6,
                      "surface/solid: total mesh area matches the solid's surface area (tolerance 1e-6)");
            }
        }
    }

    // ----------------------------------------------------------------- curve meshes
    std::cout << "\n[8] Line meshes: edges and compounds of edges\n";
    {
        TopExp_Explorer edgeExplorer(box, TopAbs_EDGE);
        Check(edgeExplorer.More(), "curve: box has an edge");
        if (edgeExplorer.More()) {
            const TopoDS_Shape firstEdge = edgeExplorer.Current();
            GmshMeshOptions curveOptions;
            curveOptions.maxElementSize = 1.5;
            const GmshCurveMeshResult curve =
                GmshMesher::GenerateCurve(firstEdge, curveOptions);
            Check(curve.success, "curve/order1: line meshing succeeds (error: " + curve.error + ")");
            if (curve.success) {
                const GmshCurveMesh& mesh = curve.mesh;
                std::cout << "  curve/order1: " << mesh.nodeCount() << " nodes, "
                          << mesh.segmentCount() << " segments\n";
                Check(IndexedConnectivityValid(mesh.nodeCoordinates, mesh.connectivity, 2),
                      "curve/order1: connectivity indices are in range");
                Check(mesh.order == 1 && mesh.nodesPerSegment() == 2,
                      "curve/order1: 2 nodes per segment");
                Check(mesh.segmentCount() > 0, "curve/order1: mesh is not empty");
                const double expectedLength = ShapeLength(firstEdge);
                const double relativeError =
                    std::abs(PolylineLength(mesh) - expectedLength) / expectedLength;
                Check(relativeError < 1e-6,
                      "curve/order1: polyline length matches the BRep edge length (tolerance 1e-6)");
            }

            GmshMeshOptions quadraticCurveOptions = curveOptions;
            quadraticCurveOptions.order = 2;
            const GmshCurveMeshResult quadraticCurve =
                GmshMesher::GenerateCurve(firstEdge, quadraticCurveOptions);
            Check(quadraticCurve.success,
                  "curve/order2: quadratic line meshing succeeds (error: "
                      + quadraticCurve.error + ")");
            if (quadraticCurve.success) {
                Check(quadraticCurve.mesh.order == 2 && quadraticCurve.mesh.nodesPerSegment() == 3,
                      "curve/order2: 3 nodes per segment");
                Check(quadraticCurve.mesh.connectivity.size()
                          == quadraticCurve.mesh.segmentCount() * 3,
                      "curve/order2: connectivity is laid out as 3 nodes per segment");
            }

            TopoDS_Compound twoEdges;
            BRep_Builder builder;
            builder.MakeCompound(twoEdges);
            TopExp_Explorer compoundEdges(box, TopAbs_EDGE);
            int addedEdges = 0;
            double expectedCompoundLength = 0.0;
            while (compoundEdges.More() && addedEdges < 2) {
                builder.Add(twoEdges, compoundEdges.Current());
                expectedCompoundLength += ShapeLength(compoundEdges.Current());
                ++addedEdges;
                compoundEdges.Next();
            }
            Check(addedEdges == 2, "curve/compound: two edges collected");
            if (addedEdges == 2) {
                const GmshCurveMeshResult compoundCurve =
                    GmshMesher::GenerateCurve(twoEdges, curveOptions);
                Check(compoundCurve.success,
                      "curve/compound: meshing a TopoDS_Compound of two edges succeeds (error: "
                          + compoundCurve.error + ")");
                if (compoundCurve.success) {
                    const double relativeError =
                        std::abs(PolylineLength(compoundCurve.mesh) - expectedCompoundLength)
                        / expectedCompoundLength;
                    Check(relativeError < 1e-6,
                          "curve/compound: polyline length matches both edges (tolerance 1e-6)");
                }
            }

            const GmshSurfaceMeshResult wrongType =
                GmshMesher::GenerateSurface(firstEdge, curveOptions);
            Check(!wrongType.success && wrongType.error.find("no surface") != std::string::npos,
                  "curve: an edge passed to GenerateSurface is rejected with a clear error");

            const GmshCurveMeshResult wholeCurve =
                GmshMesher::GenerateCurve(box, curveOptions);
            Check(wholeCurve.success,
                  "curve/solid: GenerateCurve on a solid meshes all boundary edges (error: "
                      + wholeCurve.error + ")");
            if (wholeCurve.success) {
                const double expectedLength = UniqueEdgeLength(box);
                const double relativeError =
                    std::abs(PolylineLength(wholeCurve.mesh) - expectedLength) / expectedLength;
                Check(relativeError < 1e-6,
                      "curve/solid: total polyline length matches the solid's edges (tolerance 1e-6)");
            }
        }
    }

    // ------------------------------------------------- algorithm / optimizer options
    std::cout << "\n[9] Gmsh algorithm and optimizer options\n";
    {
        GmshMeshOptions hxtOptions = boxOptions;
        hxtOptions.algorithm2D = 5;       // Delaunay
        hxtOptions.algorithm3D = 10;      // HXT
        hxtOptions.optimize = false;
        hxtOptions.smoothingSteps = 0;
        const GmshMeshResult hxt = GmshMesher::GenerateTetrahedral(box, hxtOptions);
        Check(hxt.success, "options: HXT volume with optimize off succeeds (error: " + hxt.error + ")");
        if (hxt.success) {
            const double relativeError = std::abs(MeshVolume(hxt.mesh) - boxVolume) / boxVolume;
            Check(relativeError < 1e-6, "options: HXT mesh volume matches the BRep box volume");
        }

        TopExp_Explorer faceExplorer(box, TopAbs_FACE);
        if (faceExplorer.More()) {
            GmshMeshOptions adaptiveOptions;
            adaptiveOptions.maxElementSize = 2.0;
            adaptiveOptions.algorithm2D = 1;   // MeshAdapt
            adaptiveOptions.optimize = false;
            adaptiveOptions.smoothingSteps = 3;
            const GmshSurfaceMeshResult adaptive =
                GmshMesher::GenerateSurface(faceExplorer.Current(), adaptiveOptions);
            Check(adaptive.success && adaptive.mesh.triangleCount() > 0,
                  "options: MeshAdapt surface with smoothing succeeds (error: " + adaptive.error + ")");
        }
    }

    std::cout << "\nGmshSmoke: " << (g_failures == 0 ? "ALL PASSED" : "FAILED")
              << " (" << g_failures << " failures)\n";
    return g_failures == 0 ? 0 : 1;
}
