#include "rasterizer.hpp"

#include <vulkan/vulkan_raii.hpp>

#include <print>

int main()
{
    try
    {
        Rasterizer engine{};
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
