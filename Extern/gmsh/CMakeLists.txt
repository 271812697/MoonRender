# Gmsh 4.15.2 is an external dependency. Its source is NOT part of this repo:
# every checkout places the pristine upstream tree at
#   Extern/gmsh/upstream/gmsh-4.15.2-source  (ignored via .gitignore)
# and Moon's build compiles it into gmsh.dll against the same OpenCASCADE as Moon.
# See README.md next to this file.
set(_moon_gmsh_source "${CMAKE_CURRENT_SOURCE_DIR}/upstream/gmsh-4.15.2-source")

if(NOT EXISTS "${_moon_gmsh_source}/CMakeLists.txt")
    message(FATAL_ERROR
        "Gmsh source is missing: ${_moon_gmsh_source}\n"
        "Gmsh is not stored in this repository. Download "
        "https://gmsh.info/src/gmsh-4.15.2-source.tgz and extract it so that "
        "${_moon_gmsh_source}/CMakeLists.txt exists. See Extern/gmsh/README.md.")
endif()

# Gmsh 4.15.2's CMakeLists unconditionally resets its DEFAULT cache entry to ON,
# so DEFAULT=0 from an enclosing project is not reliable. Pin every option that
# its opt(...) list declares in the cache explicitly: everything OFF first, then
# the set proven for the native TopoDS_Shape hand-off ON. Keeping
# TINYOBJLOADER/TINYXML2 ON is required because Gmsh 4.15.2 compiles
# GModelIO_OBJ.cpp unconditionally and includes those headers.
set(_moon_gmsh_opt_names
    3M ALGLIB ANN BAMG BLAS_LAPACK BLOSSOM BUILD_LIB BUILD_SHARED BUILD_DYNAMIC
    BUILD_ANDROID BUILD_IOS CGNS CGNS_CPEX0045 CAIRO PROFILE DINTEGRATION DOMHEX
    EIGEN FLTK GEOMETRYCENTRAL GETDP GMM GMP GRAPHICS HXT KBIPACK MATHEX MED
    MESH MESQUITE METIS MMG MPEG_ENCODE MPI MSVC_STATIC_RUNTIME MUMPS NETGEN
    NII2MESH NUMPY PETSC4PY OCC OCC_CAF OCC_STATIC OCC_TBB ONELAB ONELAB_METAMODEL
    OPENACC OPENMP OPTHOM OS_SPECIFIC_INSTALL OSMESA P4EST PACKAGE_STRIP PARSER
    PETSC PLUGINS POST POPPLER PRIVATE_API PRO QUADMESHINGTOOLS QUADTRI REVOROPT
    RPATH SLEPC SOLVER SYSTEM_CONTRIB TCMALLOC TESTS TINYOBJLOADER TINYXML2
    TOUCHBAR UNTANGLE VISUDEV VOROPP WINSLOWUNTANGLER WRAP_JAVA WRAP_PYTHON ZIPPER)
foreach(_moon_gmsh_opt IN LISTS _moon_gmsh_opt_names)
    set(ENABLE_${_moon_gmsh_opt} OFF CACHE BOOL "" FORCE)
endforeach()
foreach(_moon_gmsh_opt IN ITEMS OCC BUILD_SHARED MESH EIGEN BLOSSOM HXT TINYOBJLOADER TINYXML2)
    set(ENABLE_${_moon_gmsh_opt} ON CACHE BOOL "" FORCE)
endforeach()
# Treat the downloaded source as a release: otherwise Gmsh runs `git log` in the
# top-level source dir and embeds a Moon commit hash into its version string.
set(GMSH_RELEASE ON CACHE BOOL "" FORCE)

# Gmsh's CMake locates OpenCASCADE through the CASROOT environment variable.
# Point it at the very same OCC installation the rest of Moon uses.
if(NOT DEFINED OpenCASCADE_DIR OR NOT EXISTS "${OpenCASCADE_DIR}/inc/Standard_Version.hxx")
    message(FATAL_ERROR "Gmsh needs OpenCASCADE; OpenCASCADE_DIR='${OpenCASCADE_DIR}' is not a valid OCC root")
endif()
set(_moon_saved_casroot "$ENV{CASROOT}")
set(ENV{CASROOT} "${OpenCASCADE_DIR}")
# Let Gmsh's find_path() re-detect headers if the project's OCC path changes.
unset(OCC_INC CACHE)

# The top-level project enables Qt's autogen tools globally. Gmsh is plain C++
# and must not inherit them (it would scan its thousands of sources).
set(_moon_saved_automoc "${CMAKE_AUTOMOC}")
set(_moon_saved_autouic "${CMAKE_AUTOUIC}")
set(_moon_saved_autorcc "${CMAKE_AUTORCC}")
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

# EXCLUDE_FROM_ALL keeps Gmsh's own executable/install/doc targets out of normal
# builds. Its 'shared' library target is still built because MoonMesh depends on
# it below. The binary dir lives in Moon's build tree, not in the source tree.
add_subdirectory("${_moon_gmsh_source}" "${CMAKE_CURRENT_BINARY_DIR}/gmsh-build" EXCLUDE_FROM_ALL)

set(CMAKE_AUTOMOC "${_moon_saved_automoc}")
set(CMAKE_AUTOUIC "${_moon_saved_autouic}")
set(CMAKE_AUTORCC "${_moon_saved_autorcc}")
set(ENV{CASROOT} "${_moon_saved_casroot}")

if(NOT TARGET shared)
    message(FATAL_ERROR "Gmsh source was added but its 'shared' library target is missing")
endif()

# Upstream names its library targets 'shared'/'lib' and its executable 'gmsh'.
# Put them under the Extern/gmsh solution folder so VS does not show a root-level
# project called 'shared' (matching how the other Extern dependencies are grouped).
foreach(_moon_gmsh_upstream_target IN ITEMS shared lib gmsh)
    if(TARGET ${_moon_gmsh_upstream_target})
        set_target_properties(${_moon_gmsh_upstream_target} PROPERTIES FOLDER "Extern/gmsh")
    endif()
endforeach()

# Project-facing wrapper around Gmsh's upstream 'shared' target (which outputs
# gmsh.dll on Windows). Consumers link this target; it supplies the header path
# (via Gmsh's BUILD_INTERFACE include dir) and the GMSH_DLL macro that gmsh.h
# needs for __declspec(dllimport).
add_library(moon_gmsh INTERFACE)
target_link_libraries(moon_gmsh INTERFACE shared)
target_compile_definitions(moon_gmsh INTERFACE GMSH_DLL)
set_target_properties(moon_gmsh PROPERTIES FOLDER "Extern/gmsh")
