#pragma once

#include "scene.hpp"

#include <cstdint>
#include <optional>
#include <vector>

struct MeshDraw
{
    DrawRange range;
    std::optional<FaceWinding> frontFace{};
};

struct MeshData
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint32_t> wireframeIndices;
    std::vector<MeshDraw> draws;
    std::optional<SceneBounds> bounds;
};

MeshData loadMesh(const char* path);
