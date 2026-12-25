#pragma once

#include "vertex.hpp"

#include <cstdint>
#include <vector>

void appendGltf(const char* path, bool binary, std::vector<Vertex>& vertices,
                std::vector<std::uint32_t>& indices, std::vector<std::uint32_t>& wireframeIndices);
