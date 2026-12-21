set(TARGET_NAME GmshSmoke)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

add_executable(${TARGET_NAME} main.cpp)
target_link_libraries(${TARGET_NAME} PRIVATE MoonMesh)
target_compile_options(${TARGET_NAME} PRIVATE /utf-8)
set_target_properties(${TARGET_NAME} PROPERTIES
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/bin
    FOLDER "Tools"
)
add_custom_command(
    TARGET ${TARGET_NAME}
    POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "$<TARGET_FILE:shared>" "$<TARGET_FILE_DIR:${TARGET_NAME}>"
    COMMENT "Copying gmsh.dll for GmshSmoke"
)
