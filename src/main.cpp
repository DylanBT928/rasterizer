#include "rasterizer.hpp"

#include <vulkan/vulkan_raii.hpp>

#include <print>
#include <span>

int main(int argc, char* argv[])
{
    if (argc < 2)
    {
        std::println(stderr, "Usage: {} <model.obj> [more-models.obj ...]", argc > 0 ? argv[0] : "rasterizer");
        return 1;
    }

    try
    {
        Rasterizer engine{ std::span(argv, static_cast<std::size_t>(argc)).subspan(1) };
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
