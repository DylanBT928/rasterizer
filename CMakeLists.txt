cmake_minimum_required(VERSION 3.29)

project(rasterizer LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

find_package(Vulkan REQUIRED)
find_package(VulkanMemoryAllocator CONFIG REQUIRED)
find_package(glfw3 REQUIRED)
find_package(glm REQUIRED)
find_package(tinyobjloader REQUIRED)
find_program(SLANGC_EXECUTABLE slangc REQUIRED)
find_path(STB_INCLUDEDIR stb_image.h HINTS $ENV{CPLUS_INCLUDE_PATH} REQUIRED)
find_path(TINYGLTF_INCLUDE_DIR tiny_gltf.h REQUIRED)

set(PROJECT_DIR "${CMAKE_BINARY_DIR}/${PROJECT_NAME}")

add_executable(${PROJECT_NAME}
    src/camera.cpp
    src/main.cpp
    src/gpu_memory.cpp
    src/glfw_guard.cpp
    src/gltf_loader.cpp
    src/mesh.cpp
    src/obj_loader.cpp
    src/rasterizer.cpp
    src/scene.cpp
    src/stb_image.cpp
    src/window.cpp
)
set_target_properties(${PROJECT_NAME} PROPERTIES
    CXX_STANDARD 23
    CXX_STANDARD_REQUIRED ON
    CXX_EXTENSIONS OFF
    RUNTIME_OUTPUT_DIRECTORY "${PROJECT_DIR}"
)

target_include_directories(${PROJECT_NAME} PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/include"
    "${STB_INCLUDEDIR}"
)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE "${TINYGLTF_INCLUDE_DIR}")
target_compile_options(${PROJECT_NAME} PRIVATE
    $<$<CXX_COMPILER_ID:GNU>:-Wall;-Werror;-Wextra;-Wpedantic>
)
target_compile_definitions(${PROJECT_NAME} PRIVATE
    GLFW_INCLUDE_VULKAN
    VULKAN_HPP_DISPATCH_LOADER_DYNAMIC=1
    VULKAN_HPP_NO_STRUCT_CONSTRUCTORS=1
    VULKAN_HPP_HANDLE_ERROR_OUT_OF_DATE_AS_SUCCESS
)
target_link_libraries(${PROJECT_NAME} PRIVATE
    Vulkan::Vulkan
    GPUOpen::VulkanMemoryAllocator
    glfw
    glm::glm
    tinyobjloader::tinyobjloader
)

set(SHADERS_DIR "${PROJECT_DIR}/shaders")
set(SHADER_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(SHADER_SOURCE "${SHADER_SOURCE_DIR}/cube.slang")
set(SHADER_BINARY "${SHADERS_DIR}/cube.spv")

add_custom_command(
    OUTPUT "${SHADER_BINARY}"
    COMMAND "${CMAKE_COMMAND}" -E make_directory "${SHADERS_DIR}"
    COMMAND "${SLANGC_EXECUTABLE}" "${SHADER_SOURCE}"
        -I "${SHADER_SOURCE_DIR}"
        -target spirv
        -profile spirv_1_4
        -emit-spirv-directly
        -fvk-use-entrypoint-name
        -entry vertMain
        -entry fragMain
        -entry wireframeVertMain
        -entry wireframeFragMain
        -o "${SHADER_BINARY}"
    DEPENDS "${SHADER_SOURCE}" "${SHADER_SOURCE_DIR}/camera.slang"
    COMMENT "Compiling cube shaders"
    VERBATIM
)
add_custom_target(rasterizer_shaders DEPENDS "${SHADER_BINARY}")
add_dependencies(${PROJECT_NAME} rasterizer_shaders)
target_compile_definitions(${PROJECT_NAME} PRIVATE "RASTERIZER_SHADER_PATH=\"${SHADER_BINARY}\"")

set(CUBE_TEXTURE "${PROJECT_DIR}/textures/kitty.jpg")
configure_file(assets/textures/kitty.jpg "${CUBE_TEXTURE}" COPYONLY)
target_compile_definitions(${PROJECT_NAME} PRIVATE "RASTERIZER_TEXTURE_PATH=\"${CUBE_TEXTURE}\"")
