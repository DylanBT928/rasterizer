#pragma once

#include "vertex.hpp"

#include <glm/mat4x4.hpp>

#include <cstdint>
#include <vector>

struct DrawRange
{
    std::uint32_t firstIndex{};
    std::uint32_t indexCount{};
    std::uint32_t firstWireIndex{};
    std::uint32_t wireIndexCount{};
    glm::mat4 world{ 1.0f };
};

struct GltfScene
{
    std::vector<DrawRange> draws;
    glm::vec3 lower;
    glm::vec3 upper;
};

GltfScene appendGltf(const char* path, bool binary, std::vector<Vertex>& vertices,
                     std::vector<std::uint32_t>& indices, std::vector<std::uint32_t>& wireframeIndices);
