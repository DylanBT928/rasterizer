#pragma once

#include <glm/vec3.hpp>
#include <glm/vec4.hpp>

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

enum class AlphaMode : std::uint32_t
{
    Opaque,
    Mask,
    Blend
};

enum class TextureFilter
{
    Nearest,
    Linear
};

enum class TextureWrap
{
    Repeat,
    MirroredRepeat,
    ClampToEdge
};

struct TextureData
{
    std::uint32_t width{};
    std::uint32_t height{};
    std::vector<unsigned char> pixels;
    TextureFilter magFilter{ TextureFilter::Linear };
    TextureFilter minFilter{ TextureFilter::Linear };
    TextureFilter mipFilter{ TextureFilter::Linear };
    TextureWrap wrapU{ TextureWrap::Repeat };
    TextureWrap wrapV{ TextureWrap::Repeat };
    bool mipmapped{ true };
};

struct Material
{
    std::string name;
    glm::vec4 baseColorFactor{ 1.0f };
    glm::vec4 uvTransform{ 1.0f, 1.0f, 0.0f, 0.0f };
    int baseColorTexture{ -1 }; // index into the loaded texture array
    AlphaMode alphaMode{ AlphaMode::Opaque };
    float alphaCutoff{ 0.5f };
    bool doubleSided{};

    // retained for a later PBR pass; texture indices refer to the source asset
    float metallicFactor{ 1.0f };
    float roughnessFactor{ 1.0f };
    glm::vec3 emissiveFactor{ 0.0f };
    int metallicRoughnessTexture{ -1 };
    int normalTexture{ -1 };
    int occlusionTexture{ -1 };
    int emissiveTexture{ -1 };
    float normalScale{ 1.0f };
    float occlusionStrength{ 1.0f };
};

TextureData decodeTexture(std::span<const unsigned char> bytes, std::string_view source);
TextureData loadTexture(const std::filesystem::path& path);
