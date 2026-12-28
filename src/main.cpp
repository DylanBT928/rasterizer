#include "rasterizer.hpp"

#include <vulkan/vulkan_raii.hpp>

#include <exception>
#include <filesystem>
#include <print>

int main(int argc, char* argv[])
{
    if (argc != 2)
    {
        std::print(stderr, "usage: {} <asset>\n", argc > 0 ? argv[0] : "rasterizer");
        return 1;
    }

    try
    {
        const auto extension{ std::filesystem::path(argv[1]).extension() };
        if (extension != ".obj" && extension != ".gltf" && extension != ".glb")
        {
            std::print(stderr, "unsupported asset '{}': expected .obj, .gltf, or .glb\n", argv[1]);
            return 1;
        }
        Rasterizer engine{ argv[1] };
        engine.run();
    }
    catch (const vk::SystemError& e)
    {
        std::print(stderr, "vulkan error: {}\n", e.what());
        return 1;
    }
    catch (const std::exception& e)
    {
        std::print(stderr, "error: {}\n", e.what());
        return 1;
    }
}
