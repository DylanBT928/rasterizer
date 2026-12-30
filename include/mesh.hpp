#pragma once

#include "material.hpp"
#include "scene.hpp"

#include <cstdint>
#include <optional>
#include <vector>

struct MeshDraw
{
    DrawRange range;
    std::optional<FaceWinding> frontFace{};
    std::uint32_t materialIndex{};
    bool hasTexcoords{};
};

struct MeshData
{
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<std::uint32_t> wireframeIndices;
    std::vector<MeshDraw> draws;
    std::vector<Material> materials;
    std::vector<TextureData> textures;
    std::optional<SceneBounds> bounds;
};

MeshData loadMesh(const char* path);
