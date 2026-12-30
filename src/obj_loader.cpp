#include "obj_loader.hpp"

#include <stb_image.h>
#include <tiny_obj_loader.h>

#include <glm/common.hpp>
#include <glm/geometric.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <format>
#include <limits>
#include <map>
#include <optional>
#include <print>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>

static bool hasAlpha(const TextureData& texture)
{
    for (std::size_t i{ 3 }; i < texture.pixels.size(); i += 4)
    {
        if (texture.pixels[i] != 255)
        {
            return true;
        }
    }

    return false;
}

ObjModel appendObj(const char* path, std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
                   std::vector<std::uint32_t>& wireframeIndices)
{
    tinyobj::attrib_t attributes{};
    std::vector<tinyobj::shape_t> shapes{};
    std::vector<tinyobj::material_t> materials{};
    std::string warning{};
    std::string error{};
    const auto materialDirectory{ std::filesystem::path(path).parent_path().string() };
    if (tinyobj::LoadObj(&attributes, &shapes, &materials, &warning, &error, path, materialDirectory.c_str()) == false)
    {
        throw std::runtime_error(std::format("failed to load obj '{}': {}", path, error));
    }
    if (warning.empty() == false)
    {
        std::print(stderr, "obj warning ({}): {}\n", path, warning);
    }

    ObjModel result{};
    result.materials.emplace_back();
    for (const auto& source : materials)
    {
        Material material{};
        material.name = source.name;
        const bool hasDiffuse{ source.diffuse[0] != 0.0f || source.diffuse[1] != 0.0f || source.diffuse[2] != 0.0f };
        material.baseColorFactor = { hasDiffuse ? source.diffuse[0] : 1.0f,
                                     hasDiffuse ? source.diffuse[1] : 1.0f,
                                     hasDiffuse ? source.diffuse[2] : 1.0f,
                                     source.dissolve };
        material.alphaMode = source.dissolve < 1.0f || !source.alpha_texname.empty()
                                 ? AlphaMode::Blend
                                 : AlphaMode::Opaque;
        material.metallicFactor = source.metallic;
        material.roughnessFactor = source.roughness;
        material.emissiveFactor = { source.emission[0], source.emission[1], source.emission[2] };
        material.uvTransform = { source.diffuse_texopt.scale[0], source.diffuse_texopt.scale[1],
                                 source.diffuse_texopt.origin_offset[0], source.diffuse_texopt.origin_offset[1] };
        result.materials.push_back(std::move(material));
    }

    std::vector<bool> textureLoaded(materials.size());
    const auto loadMaterialTexture = [&](std::size_t index)
    {
        if (textureLoaded[index])
        {
            return;
        }

        textureLoaded[index] = true;

        const auto& source{ materials[index] };
        if (source.diffuse_texname.empty() && source.alpha_texname.empty())
        {
            return;
        }

        std::optional<TextureData> texture{};
        if (!source.diffuse_texname.empty())
        {
            texture = loadTexture(std::filesystem::path(materialDirectory) / source.diffuse_texname);
        }
        if (!source.alpha_texname.empty())
        {
            const auto alphaPath{ std::filesystem::path(materialDirectory) / source.alpha_texname };
            const auto alpha{ loadTexture(alphaPath) };
            int width{};
            int height{};
            int channels{};
            if (stbi_info(alphaPath.string().c_str(), &width, &height, &channels) == 0)
            {
                throw std::runtime_error("failed to inspect OBJ alpha texture: " + alphaPath.string());
            }
            const bool alphaChannel{ (channels == 2 || channels == 4) && hasAlpha(alpha) };
            if (!texture)
            {
                texture = alpha;
                std::fill(texture->pixels.begin(), texture->pixels.end(), 255);
            }
            for (std::uint32_t y{}; y < texture->height; ++y)
            {
                for (std::uint32_t x{}; x < texture->width; ++x)
                {
                    const auto maskX{ static_cast<std::uint64_t>(x) * alpha.width / texture->width };
                    const auto maskY{ static_cast<std::uint64_t>(y) * alpha.height / texture->height };
                    const auto mask{ alpha.pixels[4 * (maskY * alpha.width + maskX) + (alphaChannel ? 3 : 0)] };
                    auto& opacity{ texture->pixels[4 * (static_cast<std::size_t>(y) * texture->width + x) + 3] };
                    opacity = static_cast<unsigned char>((static_cast<unsigned>(opacity) * mask + 127) / 255);
                }
            }
        }
        if (source.diffuse_texopt.clamp)
        {
            texture->wrapU = TextureWrap::ClampToEdge;
            texture->wrapV = TextureWrap::ClampToEdge;
        }
        if (hasAlpha(*texture))
        {
            result.materials[index + 1].alphaMode = AlphaMode::Blend;
        }
        result.materials[index + 1].baseColorTexture = static_cast<int>(result.textures.size());
        result.textures.push_back(std::move(*texture));
    };

    const auto vertexCount{ attributes.vertices.size() / 3 };
    const auto texcoordCount{ attributes.texcoords.size() / 2 };
    constexpr auto maxCount{ std::numeric_limits<std::uint32_t>::max() };
    if (vertexCount == 0)
    {
        throw std::runtime_error(std::format("obj '{}' has no vertices", path));
    }
    const auto positionAt{ [&attributes](std::size_t index)
                           {
                               const auto base{ 3 * index };
                               return glm::vec3{ attributes.vertices[base], attributes.vertices[base + 1],
                                                 attributes.vertices[base + 2] };
                           } };
    auto lower{ glm::vec3(std::numeric_limits<float>::max()) };
    auto upper{ glm::vec3(std::numeric_limits<float>::lowest()) };
    for (std::size_t i{}; i < vertexCount; ++i)
    {
        const auto position{ positionAt(i) };
        if (std::isfinite(position.x) == false || std::isfinite(position.y) == false || std::isfinite(position.z) == false)
        {
            throw std::runtime_error(std::format("obj '{}' has a non-finite vertex position", path));
        }
        lower = glm::min(lower, position);
        upper = glm::max(upper, position);
    }

    const auto extent{ upper - lower };
    const auto longestSide{ std::max({ extent.x, extent.y, extent.z }) };
    if (longestSide <= 0.0f || std::isfinite(longestSide) == false)
    {
        throw std::runtime_error(std::format("obj '{}' has unsupported bounds", path));
    }
    const auto center{ lower + extent * 0.5f };

    const auto firstIndex{ indices.size() };
    // obj position can have different UVs on either side of a seam
    std::map<std::pair<int, int>, std::uint32_t> verticesByIndex{};
    std::set<std::pair<int, int>> wireframeEdges{};
    for (const auto& shape : shapes)
    {
        const auto& mesh{ shape.mesh };
        if (std::ranges::any_of(mesh.num_face_vertices, [](auto count)
                                { return count != 3; }))
        {
            throw std::runtime_error(std::format("obj '{}' contains a face that could not be triangulated", path));
        }
        if (mesh.indices.size() > maxCount - indices.size())
        {
            throw std::runtime_error(std::format("obj '{}' exceeds the index limit", path));
        }
        for (std::size_t i{}; i < mesh.indices.size(); i += 3)
        {
            const std::span triangle{ mesh.indices.data() + i, 3 };
            const auto face{ i / 3 };
            const auto sourceMaterial{ face < mesh.material_ids.size() ? mesh.material_ids[face] : -1 };
            if (sourceMaterial < -1 ||
                (sourceMaterial >= 0 && static_cast<std::size_t>(sourceMaterial) >= materials.size()))
            {
                throw std::runtime_error(std::format("obj '{}' references an invalid material", path));
            }
            const auto materialIndex{ static_cast<std::uint32_t>(sourceMaterial + 1) };
            if (sourceMaterial != -1)
            {
                loadMaterialTexture(static_cast<std::size_t>(sourceMaterial));
            }
            bool hasTexcoords{ true };
            for (const auto& index : triangle)
            {
                if (index.vertex_index < 0 || static_cast<std::size_t>(index.vertex_index) >= vertexCount)
                {
                    throw std::runtime_error(std::format("obj '{}' references an invalid vertex", path));
                }
                if (index.texcoord_index == -1)
                {
                    hasTexcoords = false;
                }
                else if (index.texcoord_index < 0 || static_cast<std::size_t>(index.texcoord_index) >= texcoordCount)
                {
                    throw std::runtime_error(std::format("obj '{}' references an invalid texture coordinate", path));
                }
            }

            const bool textured{ hasTexcoords && result.materials[materialIndex].baseColorTexture != -1 };
            if (result.draws.empty() || result.draws.back().materialIndex != materialIndex ||
                result.draws.back().hasTexcoords != textured)
            {
                if (!result.draws.empty())
                {
                    auto& previous{ result.draws.back().range };
                    previous.indexCount = static_cast<std::uint32_t>(indices.size() - previous.firstIndex);
                    previous.wireIndexCount = static_cast<std::uint32_t>(wireframeIndices.size() - previous.firstWireIndex);
                }
                result.draws.push_back({ .range = { .firstIndex = static_cast<std::uint32_t>(indices.size()),
                                                    .firstWireIndex = static_cast<std::uint32_t>(wireframeIndices.size()) },
                                         .materialIndex = materialIndex,
                                         .hasTexcoords = textured });
            }

            // partially mapped triangle uses vertex colors for all three corners
            const auto triangleStart{ indices.size() };
            for (const auto& index : triangle)
            {
                const int uvIndex{ hasTexcoords ? index.texcoord_index : -1 };
                const auto [entry, inserted]{ verticesByIndex.try_emplace(
                    std::pair{ index.vertex_index, uvIndex }, static_cast<std::uint32_t>(vertices.size())) };
                if (inserted)
                {
                    if (vertices.size() >= maxCount)
                    {
                        throw std::runtime_error(std::format("obj '{}' exceeds the vertex limit", path));
                    }
                    const auto positionIndex{ static_cast<std::size_t>(index.vertex_index) };
                    glm::vec4 color{ 1.0f };
                    if (attributes.colors.size() == attributes.vertices.size())
                    {
                        const auto base{ 3 * positionIndex };
                        color = { attributes.colors[base], attributes.colors[base + 1], attributes.colors[base + 2], 1.0f };
                    }
                    glm::vec2 uv{ 0.0f };
                    if (hasTexcoords)
                    {
                        const auto base{ 2 * static_cast<std::size_t>(uvIndex) };
                        // obj v starts at the bottom and stb_image decodes the top row first
                        uv = { attributes.texcoords[base], 1.0f - attributes.texcoords[base + 1] };
                        if (std::isfinite(uv.x) == false || std::isfinite(uv.y) == false)
                        {
                            throw std::runtime_error(std::format("obj '{}' has a nonfinite texture coordinate", path));
                        }
                    }
                    vertices.push_back({ (positionAt(positionIndex) - center) / longestSide, color, uv });
                }
                indices.push_back(entry->second);
            }

            // key each undirected edge by obj positions so UV splits are not duplicated
            for (std::size_t corner{}; corner < triangle.size(); ++corner)
            {
                const auto next{ (corner + 1) % triangle.size() };
                const auto [low, high]{ std::minmax(triangle[corner].vertex_index, triangle[next].vertex_index) };
                if (wireframeEdges.emplace(low, high).second)
                {
                    wireframeIndices.push_back(indices[triangleStart + corner]);
                    wireframeIndices.push_back(indices[triangleStart + next]);
                }
            }
        }
    }
    if (indices.size() == firstIndex)
    {
        throw std::runtime_error(std::format("obj '{}' has no faces", path));
    }

    // signed volume identifies the global winding of a consistently oriented shell
    // near-zero volume (like a flat model) has no reliable orientation so keep it two-sided
    double signedVolume{};
    double absoluteVolume{};
    for (std::size_t i{ firstIndex }; i < indices.size(); i += 3)
    {
        const glm::dvec3 a{ vertices[indices[i]].position };
        const glm::dvec3 b{ vertices[indices[i + 1]].position };
        const glm::dvec3 c{ vertices[indices[i + 2]].position };
        const double volume{ glm::dot(a, glm::cross(b, c)) };
        signedVolume += volume;
        absoluteVolume += std::abs(volume);
    }

    std::optional<FaceWinding> frontFace{};
    if (absoluteVolume > 0.0 && std::abs(signedVolume) > absoluteVolume * 1e-6)
    {
        frontFace = signedVolume > 0.0 ? FaceWinding::CounterClockwise : FaceWinding::Clockwise;
    }

    auto& last{ result.draws.back().range };
    last.indexCount = static_cast<std::uint32_t>(indices.size() - last.firstIndex);
    last.wireIndexCount = static_cast<std::uint32_t>(wireframeIndices.size() - last.firstWireIndex);

    for (auto& draw : result.draws)
    {
        draw.frontFace = frontFace;
    }

    return result;
}
