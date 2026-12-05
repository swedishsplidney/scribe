find_package(Vulkan REQUIRED)
find_program(SCRIBE_GLSLC glslc REQUIRED)

add_library(scribe_vulkan STATIC scribe_vulkan.cpp)
add_library(scribe::vulkan ALIAS scribe_vulkan)

target_include_directories(scribe_vulkan PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(scribe_vulkan PUBLIC scribe::scribe Vulkan::Vulkan)

# compile shaders
set(SCRIBE_SHADER_OUT ${CMAKE_BINARY_DIR}/shaders)
set(SCRIBE_SPV "")
foreach(shader ui.vert ui.frag)
    add_custom_command(
            OUTPUT ${SCRIBE_SHADER_OUT}/${shader}.spv
            COMMAND ${CMAKE_COMMAND} -E make_directory ${SCRIBE_SHADER_OUT}
            COMMAND ${SCRIBE_GLSLC} ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
            -o ${SCRIBE_SHADER_OUT}/${shader}.spv
            DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}
            COMMENT "glslc ${shader}")
    list(APPEND SCRIBE_SPV ${SCRIBE_SHADER_OUT}/${shader}.spv)
endforeach()

add_custom_target(scribe_shaders DEPENDS ${SCRIBE_SPV})
add_dependencies(scribe_vulkan scribe_shaders)

target_compile_definitions(scribe_vulkan PUBLIC SCRIBE_SHADER_DIR="${SCRIBE_SHADER_OUT}")