#pragma once

#include "glfw_guard.hpp"
#include "window.hpp"

#include <vulkan/vulkan_raii.hpp>

#include <vector>

class Rasterizer
{
  public:
    Rasterizer();

    Rasterizer(const Rasterizer&) = delete;
    Rasterizer(Rasterizer&&) = delete;

    Rasterizer& operator=(const Rasterizer&) = delete;
    Rasterizer& operator=(Rasterizer&&) = delete;

    void run();

  private:
    void initVulkan();

    void createInstance();
    std::vector<const char*> getRequiredInstanceExtensions();

    void setupDebugMessenger();
    static VKAPI_ATTR vk::Bool32 VKAPI_CALL debugCallback(vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
                                                          vk::DebugUtilsMessageTypeFlagsEXT type,
                                                          const vk::DebugUtilsMessengerCallbackDataEXT* pCallbackData,
                                                          void* pUserData);

    void createSurface();

    void pickPhysicalDevice();
    bool isPhysicalDeviceSuitable(const vk::raii::PhysicalDevice& pd);
    void createLogicalDevice();

#ifdef NDEBUG
    static constexpr bool enableValidationLayers{ false };
#else
    static constexpr bool enableValidationLayers{ true };
#endif

    static constexpr int width{ 800 };
    static constexpr int height{ 600 };

    GlfwGuard glfwGuard{};
    Window window{ width, height, "rasterizer" };

    vk::raii::Context context{};
    vk::raii::Instance instance{ nullptr };
    vk::raii::DebugUtilsMessengerEXT debugMessenger{ nullptr };
    const std::vector<const char*> validationLayers{ "VK_LAYER_KHRONOS_validation" };

    vk::raii::PhysicalDevice physicalDevice{ nullptr };
    vk::raii::Device device{ nullptr };

    std::vector<const char*> requiredDeviceExtension{ vk::KHRSwapchainExtensionName };
    vk::raii::Queue graphicsQueue{ nullptr };

    vk::raii::SurfaceKHR surface{ nullptr };
};
