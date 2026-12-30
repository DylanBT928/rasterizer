#include "material.hpp"

#include <stb_image.h>

#include <format>
#include <limits>
#include <memory>
#include <stdexcept>

TextureData decodeTexture(std::span<const unsigned char> bytes, std::string_view source)
{
    if (bytes.empty() || bytes.size() > static_cast<std::size_t>(std::numeric_limits<int>::max()))
    {
        throw std::runtime_error(std::format("invalid image data for '{}'", source));
    }

    int width{};
    int height{};
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{
        stbi_load_from_memory(bytes.data(), static_cast<int>(bytes.size()), &width, &height, nullptr, STBI_rgb_alpha),
        stbi_image_free
    };

    if (!pixels || width <= 0 || height <= 0 ||
        static_cast<std::size_t>(width) > std::numeric_limits<std::size_t>::max() / STBI_rgb_alpha / static_cast<std::size_t>(height))
    {
        throw std::runtime_error(std::format("failed to decode image '{}': {}", source, stbi_failure_reason()));
    }

    const auto size{ static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * STBI_rgb_alpha };
    TextureData texture{};
    texture.width = static_cast<std::uint32_t>(width);
    texture.height = static_cast<std::uint32_t>(height);
    texture.pixels.assign(pixels.get(), pixels.get() + size);

    return texture;
}

TextureData loadTexture(const std::filesystem::path& path)
{
    int width{};
    int height{};
    const auto name{ path.string() };
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{
        stbi_load(name.c_str(), &width, &height, nullptr, STBI_rgb_alpha), stbi_image_free
    };

    if (!pixels || width <= 0 || height <= 0 ||
        static_cast<std::size_t>(width) > std::numeric_limits<std::size_t>::max() / STBI_rgb_alpha / static_cast<std::size_t>(height))
    {
        throw std::runtime_error(std::format("failed to decode image '{}': {}", name, stbi_failure_reason()));
    }

    const auto size{ static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * STBI_rgb_alpha };
    TextureData texture{};
    texture.width = static_cast<std::uint32_t>(width);
    texture.height = static_cast<std::uint32_t>(height);
    texture.pixels.assign(pixels.get(), pixels.get() + size);

    return texture;
}
