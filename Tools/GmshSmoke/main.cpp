// Runtime smoke test for the vendored Gmsh + MoonMesh integration.
// Builds OCC geometry in-process and hands native TopoDS_Shape objects straight to
// Gmsh (gmsh::model::occ::importShapesNativePointer), then checks the tetrahedral mesh.

#include "GmshMesher.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRepFilletAPI_MakeFillet.hxx>
#include <BRepGProp.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <GProp_GProps.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS.hxx>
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

    std::cout << "\nGmshSmoke: " << (g_failures == 0 ? "ALL PASSED" : "FAILED")
              << " (" << g_failures << " failures)\n";
    return g_failures == 0 ? 0 : 1;
}
