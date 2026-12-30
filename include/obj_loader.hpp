#pragma once

#include "mesh.hpp"

#include <cstdint>
#include <vector>

struct ObjModel
{
    std::vector<MeshDraw> draws;
    std::vector<Material> materials;
    std::vector<TextureData> textures;
};

ObjModel appendObj(const char* path, std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
                   std::vector<std::uint32_t>& wireframeIndices);
