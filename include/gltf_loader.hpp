#pragma once

#include "mesh.hpp"

#include <cstdint>
#include <vector>

struct GltfScene
{
    std::vector<MeshDraw> draws;
    std::vector<Material> materials;
    std::vector<TextureData> textures;
    glm::vec3 lower;
    glm::vec3 upper;
};

struct MeshGeometry
{
    std::vector<MeshDraw> ranges;
    glm::vec3 lower;
    glm::vec3 upper;
};

struct NodeInstance
{
    int index;
    glm::dmat4 parent;
};

GltfScene appendGltf(const char* path, bool binary, std::vector<Vertex>& vertices,
                     std::vector<std::uint32_t>& indices, std::vector<std::uint32_t>& wireframeIndices);
