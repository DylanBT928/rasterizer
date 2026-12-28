#pragma once

#include "scene.hpp"

#include <cstdint>
#include <optional>
#include <vector>

struct ObjModel
{
    DrawRange range;
    std::optional<FaceWinding> frontFace;
};

ObjModel appendObj(const char* path, std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
                   std::vector<std::uint32_t>& wireframeIndices);
