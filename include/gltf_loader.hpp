#pragma once

#include "scene.hpp"

#include <cstdint>
#include <vector>

struct GltfScene
{
    std::vector<DrawRange> draws;
    glm::vec3 lower;
    glm::vec3 upper;
};

GltfScene appendGltf(const char* path, bool binary, std::vector<Vertex>& vertices,
                     std::vector<std::uint32_t>& indices, std::vector<std::uint32_t>& wireframeIndices);
