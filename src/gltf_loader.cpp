#include "gltf_loader.hpp"

#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_STB_IMAGE
#define TINYGLTF_NO_STB_IMAGE_WRITE
#include <tiny_gltf.h>

#include <glm/common.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/gtc/matrix_inverse.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <bit>
#include <cmath>
#include <format>
#include <limits>
#include <optional>
#include <print>
#include <set>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

template <typename T>
static const T& gltfEntry(const std::vector<T>& entries, int index, const char* kind)
{
    if (index < 0 || static_cast<std::size_t>(index) >= entries.size())
    {
        throw std::runtime_error(std::format("invalid glTF {} index", kind));
    }
    return entries[index];
}

struct GltfAccessor
{
    GltfAccessor(const tinygltf::Model& model, int index)
        : description{ gltfEntry(model.accessors, index, "accessor") }
    {
        if (description.sparse.isSparse)
        {
            throw std::runtime_error("sparse glTF accessors are not supported");
        }

        const auto& view{ gltfEntry(model.bufferViews, description.bufferView, "buffer view") };
        const auto& buffer{ gltfEntry(model.buffers, view.buffer, "buffer").data };
        const auto strideBytes{ description.ByteStride(view) };
        const auto componentBytes{ tinygltf::GetComponentSizeInBytes(description.componentType) };
        const auto components{ tinygltf::GetNumComponentsInType(description.type) };
        if (componentBytes < 1 || componentBytes > 4 || components < 1 || strideBytes < componentBytes * components ||
            view.byteOffset > buffer.size() || view.byteLength > buffer.size() - view.byteOffset ||
            description.byteOffset > view.byteLength || description.count == 0)
        {
            throw std::runtime_error("invalid glTF accessor layout");
        }

        stride = static_cast<std::size_t>(strideBytes);
        componentSize = static_cast<std::size_t>(componentBytes);

        const auto available{ view.byteLength - description.byteOffset };
        const auto elementSize{ componentSize * components };
        if (elementSize > available || description.count - 1 > (available - elementSize) / stride)
        {
            throw std::runtime_error("glTF accessor exceeds its buffer view");
        }

        data = buffer.data() + view.byteOffset + description.byteOffset;
    }

    std::uint32_t bits(std::size_t element, std::size_t component = 0) const
    {
        const auto* bytes{ data + element * stride + component * componentSize };
        std::uint32_t result{};

        for (std::size_t i{}; i < componentSize; ++i)
        {
            result |= static_cast<std::uint32_t>(bytes[i]) << (8 * i);
        }

        return result;
    }

    float color(std::size_t element, std::size_t component) const
    {
        const auto value{ bits(element, component) };
        if (description.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
        {
            return std::bit_cast<float>(value);
        }

        return static_cast<float>(value) / (componentSize == 1 ? 255.0f : 65535.0f);
    }

    const tinygltf::Accessor& description;
    const unsigned char* data{};
    std::size_t stride{};
    std::size_t componentSize{};
};

static glm::dmat4 gltfNodeMatrix(const tinygltf::Node& node)
{
    glm::dmat4 result{ 1.0 };
    if (node.matrix.size() == 16)
    {
        for (int column{}; column < 4; ++column)
        {
            for (int row{}; row < 4; ++row)
            {
                result[column][row] = node.matrix[4 * column + row];
            }
        }
        return result;
    }
    if (node.translation.size() == 3)
    {
        result = glm::translate(result, glm::dvec3{ node.translation[0], node.translation[1], node.translation[2] });
    }
    if (node.rotation.size() == 4)
    {
        result *= glm::mat4_cast(glm::dquat{ node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2] });
    }
    if (node.scale.size() == 3)
    {
        result = glm::scale(result, glm::dvec3{ node.scale[0], node.scale[1], node.scale[2] });
    }
    return result;
}

static TextureWrap gltfWrap(int wrap)
{
    switch (wrap)
    {
    case TINYGLTF_TEXTURE_WRAP_REPEAT:
        return TextureWrap::Repeat;
    case TINYGLTF_TEXTURE_WRAP_MIRRORED_REPEAT:
        return TextureWrap::MirroredRepeat;
    case TINYGLTF_TEXTURE_WRAP_CLAMP_TO_EDGE:
        return TextureWrap::ClampToEdge;
    default:
        throw std::runtime_error("unsupported glTF texture wrap mode");
    }
}

static void applyGltfSampler(TextureData& texture, const tinygltf::Sampler& sampler)
{
    texture.wrapU = gltfWrap(sampler.wrapS);
    texture.wrapV = gltfWrap(sampler.wrapT);
    texture.magFilter = sampler.magFilter == TINYGLTF_TEXTURE_FILTER_NEAREST ? TextureFilter::Nearest
                                                                             : TextureFilter::Linear;
    switch (sampler.minFilter)
    {
    case TINYGLTF_TEXTURE_FILTER_NEAREST:
    case TINYGLTF_TEXTURE_FILTER_LINEAR:
        texture.mipmapped = false;
        texture.minFilter = sampler.minFilter == TINYGLTF_TEXTURE_FILTER_NEAREST ? TextureFilter::Nearest
                                                                                 : TextureFilter::Linear;
        break;
    case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST:
    case TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_LINEAR:
        texture.minFilter = TextureFilter::Nearest;
        texture.mipFilter = sampler.minFilter == TINYGLTF_TEXTURE_FILTER_NEAREST_MIPMAP_NEAREST
                                ? TextureFilter::Nearest
                                : TextureFilter::Linear;
        break;
    case -1:
    case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_NEAREST:
    case TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_LINEAR:
        texture.minFilter = TextureFilter::Linear;
        texture.mipFilter = sampler.minFilter == TINYGLTF_TEXTURE_FILTER_LINEAR_MIPMAP_NEAREST
                                ? TextureFilter::Nearest
                                : TextureFilter::Linear;
        break;
    default:
        throw std::runtime_error("unsupported glTF minification filter");
    }

    if (sampler.magFilter != -1 && sampler.magFilter != TINYGLTF_TEXTURE_FILTER_NEAREST &&
        sampler.magFilter != TINYGLTF_TEXTURE_FILTER_LINEAR)
    {
        throw std::runtime_error("unsupported glTF magnification filter");
    }
}

GltfScene appendGltf(const char* path, bool binary, std::vector<Vertex>& vertices,
                     std::vector<std::uint32_t>& indices, std::vector<std::uint32_t>& wireframeIndices)
{
    // keep encoded image bytes and only decode referenced base-color images
    tinygltf::TinyGLTF loader{};
    loader.SetImageLoader([](tinygltf::Image* image, int, std::string*, std::string*, int, int,
                             const unsigned char* bytes, int size, void*)
                          {
                              if (size > 0)
                              {
                                  image->image.assign(bytes, bytes + size);
                                  image->as_is = true;
                              }
                              return true; },
                          nullptr);

    tinygltf::Model model{};
    std::string warning{}, error{};
    const bool loaded{ binary ? loader.LoadBinaryFromFile(&model, &error, &warning, path)
                              : loader.LoadASCIIFromFile(&model, &error, &warning, path) };
    if (!loaded)
    {
        throw std::runtime_error(std::format("failed to load glTF '{}': {}", path, error));
    }
    if (!warning.empty())
    {
        std::println(stderr, "glTF warning ({}): {}", path, warning);
    }
    if (!model.extensionsRequired.empty())
    {
        throw std::runtime_error("unsupported required glTF extension: " + model.extensionsRequired.front());
    }

    constexpr auto limit{ std::numeric_limits<std::uint32_t>::max() };
    const glm::vec3 emptyLower{ std::numeric_limits<float>::max() };
    const glm::vec3 emptyUpper{ std::numeric_limits<float>::lowest() };

    GltfScene scene{};
    scene.lower = emptyLower;
    scene.upper = emptyUpper;
    scene.materials.emplace_back();

    std::vector<int> textureSlots(model.textures.size(), -1);
    for (const auto& source : model.materials)
    {
        Material material{};
        material.name = source.name;
        const auto& pbr{ source.pbrMetallicRoughness };
        if (pbr.baseColorFactor.size() != 4 || std::ranges::any_of(pbr.baseColorFactor, [](double value)
                                                                   { return !std::isfinite(value); }))
        {
            throw std::runtime_error("invalid glTF base color factor");
        }

        material.baseColorFactor = glm::vec4{ pbr.baseColorFactor[0], pbr.baseColorFactor[1],
                                              pbr.baseColorFactor[2], pbr.baseColorFactor[3] };
        material.metallicFactor = static_cast<float>(pbr.metallicFactor);
        material.roughnessFactor = static_cast<float>(pbr.roughnessFactor);

        if (source.emissiveFactor.size() != 3)
        {
            throw std::runtime_error("invalid glTF emissive factor");
        }

        material.emissiveFactor = glm::vec3{ source.emissiveFactor[0], source.emissiveFactor[1],
                                             source.emissiveFactor[2] };
        material.metallicRoughnessTexture = pbr.metallicRoughnessTexture.index;
        material.normalTexture = source.normalTexture.index;
        material.occlusionTexture = source.occlusionTexture.index;
        material.emissiveTexture = source.emissiveTexture.index;
        material.normalScale = static_cast<float>(source.normalTexture.scale);
        material.occlusionStrength = static_cast<float>(source.occlusionTexture.strength);
        material.alphaCutoff = static_cast<float>(source.alphaCutoff);
        material.doubleSided = source.doubleSided;

        if (source.alphaMode == "MASK")
        {
            material.alphaMode = AlphaMode::Mask;
        }
        else if (source.alphaMode == "BLEND")
        {
            material.alphaMode = AlphaMode::Blend;
        }
        else if (source.alphaMode != "OPAQUE")
        {
            throw std::runtime_error("unsupported glTF alpha mode: " + source.alphaMode);
        }

        if (pbr.baseColorTexture.index != -1)
        {
            const auto& reference{ gltfEntry(model.textures, pbr.baseColorTexture.index, "texture") };
            auto& slot{ textureSlots[pbr.baseColorTexture.index] };
            if (slot == -1)
            {
                const auto& image{ gltfEntry(model.images, reference.source, "image") };
                if (image.image.empty())
                {
                    throw std::runtime_error("glTF base-color image is missing: " + image.uri);
                }
                const auto label{ image.uri.empty() ? image.name : image.uri };
                auto texture{ decodeTexture(image.image, label) };
                if (reference.sampler != -1)
                {
                    applyGltfSampler(texture, gltfEntry(model.samplers, reference.sampler, "sampler"));
                }
                slot = static_cast<int>(scene.textures.size());
                scene.textures.push_back(std::move(texture));
            }

            material.baseColorTexture = slot;
        }

        scene.materials.push_back(std::move(material));
    }

    std::vector<std::optional<MeshGeometry>> meshes(model.meshes.size());
    const auto appendPrimitive = [&](const tinygltf::Primitive& primitive, MeshGeometry& geometry)
    {
        if (primitive.mode != TINYGLTF_MODE_TRIANGLES)
        {
            throw std::runtime_error("only triangle-list glTF primitives are supported");
        }
        const auto positionEntry{ primitive.attributes.find("POSITION") };
        if (positionEntry == primitive.attributes.end())
        {
            throw std::runtime_error("glTF primitive has no POSITION attribute");
        }
        const GltfAccessor positions{ model, positionEntry->second };
        const auto count{ positions.description.count };
        if (positions.description.type != TINYGLTF_TYPE_VEC3 ||
            positions.description.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT || count > limit - vertices.size())
        {
            throw std::runtime_error("invalid glTF POSITION accessor or vertex limit exceeded");
        }
        std::optional<GltfAccessor> colors{};
        if (const auto entry{ primitive.attributes.find("COLOR_0") }; entry != primitive.attributes.end())
        {
            const auto& color{ colors.emplace(model, entry->second).description };
            const bool normalizedInteger{ color.normalized &&
                                          (color.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE ||
                                           color.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) };
            if ((color.type != TINYGLTF_TYPE_VEC3 && color.type != TINYGLTF_TYPE_VEC4) ||
                (color.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT && !normalizedInteger) || color.count != count)
            {
                throw std::runtime_error("invalid glTF COLOR_0 accessor");
            }
        }
        const auto materialIndex{ primitive.material == -1 ? 0 : primitive.material + 1 };
        if (materialIndex < 0 || static_cast<std::size_t>(materialIndex) >= scene.materials.size())
        {
            throw std::runtime_error("invalid glTF primitive material index");
        }
        std::optional<GltfAccessor> texcoords{};
        if (scene.materials[materialIndex].baseColorTexture != -1)
        {
            const auto& baseColorTexture{ model.materials[primitive.material].pbrMetallicRoughness.baseColorTexture };
            if (baseColorTexture.texCoord < 0)
            {
                throw std::runtime_error("unsupported glTF base-color texture coordinate set");
            }
            const auto attribute{ std::format("TEXCOORD_{}", baseColorTexture.texCoord) };
            const auto entry{ primitive.attributes.find(attribute) };
            if (entry == primitive.attributes.end())
            {
                throw std::runtime_error("glTF base-color texture has no " + attribute + " attribute");
            }
            const auto& accessor{ texcoords.emplace(model, entry->second).description };
            const bool normalizedInteger{ accessor.normalized &&
                                          (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE ||
                                           accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT) };
            if (accessor.type != TINYGLTF_TYPE_VEC2 ||
                (accessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT && !normalizedInteger) ||
                accessor.count != count)
            {
                throw std::runtime_error("invalid glTF base-color texture coordinates");
            }
        }

        const auto vertexBase{ static_cast<std::uint32_t>(vertices.size()) };
        for (std::size_t i{}; i < count; ++i)
        {
            const glm::vec3 position{ std::bit_cast<float>(positions.bits(i, 0)),
                                      std::bit_cast<float>(positions.bits(i, 1)),
                                      std::bit_cast<float>(positions.bits(i, 2)) };
            if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
            {
                throw std::runtime_error("non-finite glTF vertex position");
            }
            const glm::vec4 color{ colors ? glm::vec4{ colors->color(i, 0), colors->color(i, 1),
                                                       colors->color(i, 2),
                                                       colors->description.type == TINYGLTF_TYPE_VEC4 ? colors->color(i, 3) : 1.0f }
                                          : glm::vec4{ 1.0f } };
            const glm::vec2 uv{ texcoords ? glm::vec2{ texcoords->color(i, 0), texcoords->color(i, 1) }
                                          : glm::vec2{ 0.0f } };
            vertices.push_back({ position, color, uv });
        }

        const auto primitiveStart{ indices.size() };
        std::optional<GltfAccessor> sourceIndices{};
        if (primitive.indices != -1)
        {
            const auto& source{ sourceIndices.emplace(model, primitive.indices).description };
            if (source.type != TINYGLTF_TYPE_SCALAR || source.normalized ||
                (source.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE &&
                 source.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT &&
                 source.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT))
            {
                throw std::runtime_error("invalid glTF index accessor");
            }
        }
        const auto indexCount{ sourceIndices ? sourceIndices->description.count : count };
        if (indexCount % 3 != 0 || indexCount > limit - indices.size())
        {
            throw std::runtime_error("invalid glTF triangle count or index limit exceeded");
        }
        for (std::size_t i{}; i < indexCount; ++i)
        {
            const auto index{ sourceIndices ? sourceIndices->bits(i) : static_cast<std::uint32_t>(i) };
            if (index >= count)
            {
                throw std::runtime_error("glTF triangle index exceeds its vertex count");
            }
            const auto& position{ vertices[vertexBase + index].position };
            geometry.lower = glm::min(geometry.lower, position);
            geometry.upper = glm::max(geometry.upper, position);
            indices.push_back(vertexBase + index);
        }
        const auto firstWireIndex{ wireframeIndices.size() };
        std::set<std::pair<std::uint32_t, std::uint32_t>> edges{};
        for (std::size_t i{ primitiveStart }; i < indices.size(); i += 3)
        {
            for (std::size_t corner{}; corner < 3; ++corner)
            {
                const auto [low, high]{ std::minmax(indices[i + corner], indices[i + (corner + 1) % 3]) };
                if (edges.emplace(low, high).second)
                {
                    if (wireframeIndices.size() > limit - 2)
                    {
                        throw std::runtime_error("glTF wireframe index limit exceeded");
                    }
                    wireframeIndices.push_back(low);
                    wireframeIndices.push_back(high);
                }
            }
        }
        geometry.ranges.push_back({ .range = { static_cast<std::uint32_t>(primitiveStart),
                                               static_cast<std::uint32_t>(indexCount),
                                               static_cast<std::uint32_t>(firstWireIndex),
                                               static_cast<std::uint32_t>(wireframeIndices.size() - firstWireIndex) },
                                    .materialIndex = static_cast<std::uint32_t>(materialIndex),
                                    .hasTexcoords = texcoords.has_value() });
    };

    std::vector<NodeInstance> pending{};
    if (!model.scenes.empty())
    {
        const auto& selectedScene{ gltfEntry(model.scenes, model.defaultScene == -1 ? 0 : model.defaultScene, "scene") };
        for (const auto root : selectedScene.nodes)
        {
            pending.push_back({ root, glm::dmat4{ 1.0 } });
        }
    }
    else
    {
        std::vector<bool> child(model.nodes.size());
        for (const auto& node : model.nodes)
        {
            for (const auto index : node.children)
            {
                gltfEntry(model.nodes, index, "node");
                child[index] = true;
            }
        }
        for (std::size_t i{}; i < model.nodes.size(); ++i)
        {
            if (!child[i])
            {
                pending.push_back({ static_cast<int>(i), glm::dmat4{ 1.0 } });
            }
        }
    }

    std::vector<bool> seen(model.nodes.size());
    while (!pending.empty())
    {
        const auto [index, parent]{ pending.back() };
        pending.pop_back();
        const auto& node{ gltfEntry(model.nodes, index, "node") };
        if (seen[index])
        {
            throw std::runtime_error("glTF scene does not form a node tree");
        }
        seen[index] = true;
        const auto transform{ parent * gltfNodeMatrix(node) };
        if (node.mesh != -1)
        {
            const auto& mesh{ gltfEntry(model.meshes, node.mesh, "mesh") };
            auto& geometry{ meshes[node.mesh] };
            if (!geometry)
            {
                geometry.emplace(MeshGeometry{ {}, emptyLower, emptyUpper });
                for (const auto& primitive : mesh.primitives)
                {
                    appendPrimitive(primitive, *geometry);
                }
            }
            if (!geometry->ranges.empty())
            {
                const glm::mat4 world{ transform };

                for (int column{}; column < 4; ++column)
                {
                    for (int row{}; row < 4; ++row)
                    {
                        if (!std::isfinite(world[column][row]))
                        {
                            throw std::runtime_error("non-finite glTF world matrix");
                        }
                    }
                }

                for (auto draw : geometry->ranges)
                {
                    draw.range.world = world;
                    if (!scene.materials[draw.materialIndex].doubleSided)
                    {
                        draw.frontFace = glm::determinant(glm::mat3(world)) < 0.0f
                                             ? FaceWinding::Clockwise
                                             : FaceWinding::CounterClockwise;
                    }
                    scene.draws.push_back(draw);
                }

                // transform mesh bounds for each instance without copying its vertices
                for (unsigned corner{}; corner < 8; ++corner)
                {
                    const glm::vec4 local{ corner & 1 ? geometry->upper.x : geometry->lower.x,
                                           corner & 2 ? geometry->upper.y : geometry->lower.y,
                                           corner & 4 ? geometry->upper.z : geometry->lower.z, 1.0f };
                    const glm::vec3 position{ world * local };
                    if (!std::isfinite(position.x) || !std::isfinite(position.y) || !std::isfinite(position.z))
                    {
                        throw std::runtime_error("non-finite glTF scene bounds");
                    }
                    scene.lower = glm::min(scene.lower, position);
                    scene.upper = glm::max(scene.upper, position);
                }
            }
        }

        for (const auto child : node.children)
        {
            pending.push_back({ child, transform });
        }
    }

    if (scene.draws.empty())
    {
        throw std::runtime_error(std::format("glTF '{}' has no drawable triangles", path));
    }

    return scene;
}
