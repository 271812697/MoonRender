# Standalone project for the headless ECS smoke test (not part of the main build).
#
#   cmake -S Tools/SceneEcsTest -B Build/SceneEcsTest
#   cmake --build Build/SceneEcsTest --config Release
#   Build/SceneEcsTest/Release/scene_test.exe
#
# It links the Release libraries produced by the main build, so build the project first.

cmake_minimum_required(VERSION 3.16)
project(scene_ecs_test LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC OFF)
set(CMAKE_AUTOUIC OFF)
set(CMAKE_AUTORCC OFF)

set(MOON_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." CACHE PATH "MOON checkout root")
get_filename_component(MOON_ROOT "${MOON_ROOT}" ABSOLUTE)
set(BLD "${MOON_ROOT}/Build")

set(TEST_TARGETS scene_test scene_bench ecs2_test ecs2_bench moon_ecs_test)

add_executable(scene_test scene_test.cpp)
add_executable(scene_bench scene_bench.cpp)
# The new ECS layer (Ecs::Entity/Scene/managers).
add_executable(ecs2_test ecs2_test.cpp)
add_executable(ecs2_bench ecs2_bench.cpp)
# The Moon-side managers: the generic EcsManager template (Moon/core/EcsManager.h) and the
# FeatureManager that maps an entity to its Feature* (Moon/feature/FeatureManager.h).
add_executable(moon_ecs_test
    moon_ecs_test.cpp
    "${MOON_ROOT}/Moon/feature/FeatureManager.cpp"
)

# OpenCASCADE, still linked below because the main libraries and include paths are shared.
# The paths come from the main build's own OCCT setup, written there when the project was
# configured.
include("${BLD}/OpenCascadeWin_env.cmake" OPTIONAL)

foreach(target ${TEST_TARGETS})
    target_include_directories(${target} PRIVATE
        ${OpenCASCADE_INCLUDE_DIR}
        "${MOON_ROOT}/MoonRender/include"
        "${MOON_ROOT}/Moon"
        "${MOON_ROOT}/Extern/eigen-3.4.0"
        "${MOON_ROOT}/Extern/filament-utils/include"
        "${MOON_ROOT}/Extern/tinyxml2/include"
        "${MOON_ROOT}/Extern/spdlog/include"
        "${MOON_ROOT}/Extern/tracy"
        "${MOON_ROOT}/lib/freetype/include")
    target_compile_definitions(${target} PRIVATE GRAPHICS_API_OPENGL)
endforeach()

foreach(target ${TEST_TARGETS})
    target_link_libraries(${target} PRIVATE
        "${BLD}/MoonRender/Release/MoonRender.lib"
        "${BLD}/Extern/Release/glad.lib"
        "${BLD}/Extern/Release/std_image.lib"
        "${BLD}/Extern/Release/tinyxml2.lib"
        "${BLD}/Extern/Release/tracy.lib"
        "${BLD}/Extern/assimp/lib/Release/assimp-vc143-mt.lib"
        "${BLD}/Extern/assimp/contrib/zlib/Release/zlibstatic.lib"
        "${BLD}/Extern/spdlog/Release/spdlog.lib"
        "${BLD}/Extern/filament-utils/Release/filament_utils.lib"
        "${BLD}/Tools/ShaderPack/Release/MoonShader.lib"
        ${OpenCASCADE_LIBRARY_DIR}/TKernel.lib
        ${OpenCASCADE_LIBRARY_DIR}/TKMath.lib
        opengl32.lib
        ws2_32.lib
        dbghelp.lib)
endforeach()

# The tests link TKernel/TKMath through the shared test setup, so they need the kernel's DLLs at
# run time. Those are exactly the ones the main build leaves beside Moon.exe - run the tests with
# Build\bin\Release on PATH, the same way Moon.exe is started from a shell.