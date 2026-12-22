add_executable(TopoShapeManagerTest
    topo_shape_manager_test.cpp
    "${CMAKE_SOURCE_DIR}/Moon/core/component/CTopoShape.cpp"
    "${CMAKE_SOURCE_DIR}/Moon/core/component/TopoShapeManager.cpp"
)

target_include_directories(TopoShapeManagerTest PRIVATE
    "${CMAKE_SOURCE_DIR}/Moon"
)

target_link_libraries(TopoShapeManagerTest PRIVATE
    MoonGeometry
    MoonRender
    Qt${QT_VERSION_MAJOR}::Core
)

# MoonGeometry's public link list names the prebuilt Boost archives by filename.
target_link_directories(TopoShapeManagerTest PRIVATE
    "${CMAKE_SOURCE_DIR}/lib"
)

target_compile_options(TopoShapeManagerTest PRIVATE /utf-8)

set_target_properties(TopoShapeManagerTest PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin"
    FOLDER "Tests"
)

add_test(NAME TopoShapeManagerTest COMMAND TopoShapeManagerTest)
