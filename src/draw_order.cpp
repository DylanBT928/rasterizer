#include "draw_order.hpp"

#include <glm/common.hpp>
#include <glm/vec4.hpp>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <unordered_map>
#include <utility>

std::vector<DrawOrderInfo> analyzeDrawOrder(const MeshData& mesh)
{
    // reuse bounds and vertex alpha for instances of the same primitive
    std::unordered_map<std::uint64_t, GeometryInfo> geometry{};
    std::vector<std::int8_t> opaqueTextures(mesh.textures.size(), -1);
    std::vector<DrawOrderInfo> orderInfo(mesh.draws.size());

    for (std::size_t i{}; i < mesh.draws.size(); ++i)
    {
        const auto& draw{ mesh.draws[i] };
        const auto& material{ mesh.materials[draw.materialIndex] };
        if (material.alphaMode != AlphaMode::Blend)
        {
            continue;
        }

        const auto& range{ draw.range };
        const auto key{ (static_cast<std::uint64_t>(range.firstIndex) << 32) | range.indexCount };
        const auto [entry, inserted]{ geometry.try_emplace(key) };
        if (inserted)
        {
            glm::vec3 lower{ std::numeric_limits<float>::max() };
            glm::vec3 upper{ std::numeric_limits<float>::lowest() };
            bool opaqueAlpha{ true };

            for (std::size_t index{ range.firstIndex }; index < static_cast<std::size_t>(range.firstIndex) + range.indexCount; ++index)
            {
                const auto& vertex{ mesh.vertices[mesh.indices[index]] };
                lower = glm::min(lower, vertex.position);
                upper = glm::max(upper, vertex.position);
                opaqueAlpha &= vertex.color.a >= 1.0f;
            }

            entry->second = { lower + (upper - lower) * 0.5f, opaqueAlpha };
        }

        bool opaqueAlpha{ material.baseColorFactor.a >= 1.0f && entry->second.opaqueVertexAlpha };
        if (opaqueAlpha && material.baseColorTexture >= 0 && draw.hasTexcoords)
        {
            const auto textureIndex{ static_cast<std::size_t>(material.baseColorTexture) };
            auto& cached{ opaqueTextures[textureIndex] };
            if (cached == -1)
            {
                const auto& pixels{ mesh.textures[textureIndex].pixels };
                cached = 1;

                for (std::size_t pixel{ 3 }; pixel < pixels.size(); pixel += 4)
                {
                    if (pixels[pixel] != 255)
                    {
                        cached = 0;
                        break;
                    }
                }
            }

            opaqueAlpha = cached == 1;
        }

        orderInfo[i] = { entry->second.center, !opaqueAlpha };
    }

    return orderInfo;
}

std::vector<std::size_t> sortBlendedDraws(const std::vector<MeshDraw>& draws,
                                          const std::vector<DrawOrderInfo>& orderInfo,
                                          const glm::mat4& viewProjection)
{
    std::vector<SortKey> keys{};
    for (std::size_t i{}; i < draws.size(); ++i)
    {
        if (orderInfo[i].blended)
        {
            // clip-space w is positive view distance for the perspective camera
            const auto center{ draws[i].range.world * glm::vec4{ orderInfo[i].localCenter, 1.0f } };
            const auto distance{ (viewProjection * center).w };
            keys.push_back({ std::isfinite(distance) ? distance : std::numeric_limits<float>::lowest(), i });
        }
    }

    std::sort(keys.begin(), keys.end(), [](const SortKey& a, const SortKey& b)
              { return a.distance == b.distance ? a.index < b.index : a.distance > b.distance; });

    std::vector<std::size_t> result{};
    result.reserve(keys.size());
    for (const auto& key : keys)
    {
        result.push_back(key.index);
    }

    return result;
}
