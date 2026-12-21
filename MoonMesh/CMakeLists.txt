set(TARGET_NAME MoonMesh)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

file(GLOB_RECURSE MoonMesh_impl CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp")
file(GLOB_RECURSE MoonMesh_head CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/*.h" "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp")
source_group(TREE "${CMAKE_CURRENT_SOURCE_DIR}" FILES ${MoonMesh_impl} ${MoonMesh_head})
add_library(${TARGET_NAME} STATIC ${MoonMesh_impl} ${MoonMesh_head})

target_compile_options(${TARGET_NAME} PRIVATE /utf-8)

# moon_gmsh is PRIVATE: only GmshMesher.cpp includes <gmsh.h>. It wraps Gmsh's
# upstream 'shared' target and supplies its include dir and GMSH_DLL macro. The
# OCC headers are in the public GmshMesher.h (TopoDS_Shape), so their include
# paths and DLL import libraries are PUBLIC, like MoonGeometry.
target_link_libraries(${TARGET_NAME}
    PUBLIC
        ${MayoCore_LinkLibraries}
    PRIVATE
        moon_gmsh
)
target_include_directories(${TARGET_NAME} PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${Mayo_IncludeDirectories}
)
# Do not set FOLDER "Moon": the VS generator would create a solution folder named
# "Moon", which collides with the Moon executable project ("solution already
# contains an item named 'Moon'"). Like MoonGeometry/MoonRender, stay at the root.
