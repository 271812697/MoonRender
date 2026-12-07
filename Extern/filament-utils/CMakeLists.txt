# Filament's libs/utils, copied verbatim from the upstream checkout.
# See README.md for the provenance and the exact list of files.
#
# Only the subset reachable from StructureOfArrays.h / SingleInstanceComponentManager.h /
# Allocator.h was taken. Nothing in here has been modified.

set(filament_utils_SOURCE_DIR_ ${CMAKE_CURRENT_SOURCE_DIR})
file(GLOB_RECURSE filament_utils_impl CONFIGURE_DEPENDS
    "${filament_utils_SOURCE_DIR_}/src/*.cpp"
    "${filament_utils_SOURCE_DIR_}/src/*.h")
file(GLOB_RECURSE filament_utils_head CONFIGURE_DEPENDS
    "${filament_utils_SOURCE_DIR_}/include/*.h")
source_group(TREE "${filament_utils_SOURCE_DIR_}" FILES ${filament_utils_impl} ${filament_utils_head})

add_library(filament_utils STATIC ${filament_utils_impl} ${filament_utils_head})
target_include_directories(filament_utils PUBLIC
    $<BUILD_INTERFACE:${filament_utils_SOURCE_DIR_}/include>)
if(MSVC)
    # Template-heavy headers (StructureOfArrays / SICM / Allocator) overflow the
    # default number of sections per object file in debug builds.
    target_compile_options(filament_utils PRIVATE /bigobj)
endif()
set_target_properties(filament_utils PROPERTIES
    FOLDER "Extern/filament-utils"
    # The project turns these on globally; this is plain C++ with no Qt objects in it.
    AUTOMOC OFF AUTOUIC OFF AUTORCC OFF)
