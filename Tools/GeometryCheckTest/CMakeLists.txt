add_executable(GeometryCheckTest
    geometry_check_test.cpp
)

target_include_directories(GeometryCheckTest PRIVATE
    "${CMAKE_SOURCE_DIR}/MoonGeomerty"
)

target_link_libraries(GeometryCheckTest PRIVATE
    MoonGeometry
    Qt${QT_VERSION_MAJOR}::Core
)

target_link_directories(GeometryCheckTest PRIVATE
    "${CMAKE_SOURCE_DIR}/lib"
)

target_compile_options(GeometryCheckTest PRIVATE /utf-8)

set_target_properties(GeometryCheckTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    FOLDER "Tests"
)

add_test(NAME GeometryCheckTest COMMAND GeometryCheckTest)
