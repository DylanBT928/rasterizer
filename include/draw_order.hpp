#pragma once

#include "mesh.hpp"

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

#include <cstddef>
#include <vector>

struct DrawOrderInfo
{
    glm::vec3 localCenter{};
    bool blended{};
};

struct GeometryInfo
{
    glm::vec3 center{};
    bool opaqueVertexAlpha{};
};

struct SortKey
{
    float distance;
    std::size_t index;
};

std::vector<DrawOrderInfo> analyzeDrawOrder(const MeshData& mesh);
std::vector<std::size_t> sortBlendedDraws(const std::vector<MeshDraw>& draws,
                                          const std::vector<DrawOrderInfo>& orderInfo,
                                          const glm::mat4& viewProjection);
