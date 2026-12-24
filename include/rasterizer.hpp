#pragma once

#include "glfw_guard.hpp"
#include "window.hpp"

#include <glm/vec3.hpp>
#include <vulkan/vulkan_raii.hpp>

#include <array>
#include <cstdint>
#include <optional>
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
    std::optional<std::uint32_t> findGraphicsPresentQueue(const vk::raii::PhysicalDevice& pd) const;
    void createLogicalDevice();

    void createSwapchain();
    void createImageViews();
    void recreateSwapchain();

    vk::raii::ShaderModule createShaderModule(const char* path) const;
    void createGraphicsPipeline();

    void createFrameResources();
    void createPresentSemaphores();
    void updateCamera(float deltaSeconds);
    bool drawFrame();
    void recordCommandBuffer(const vk::raii::CommandBuffer& commandBuffer, std::uint32_t imageIndex) const;
    static void transitionSwapchainImage(const vk::raii::CommandBuffer& commandBuffer,
                                         const vk::ImageMemoryBarrier2& barrier);

#ifdef NDEBUG
    static constexpr bool enableValidationLayers{ false };
#else
    static constexpr bool enableValidationLayers{ true };
#endif

    static constexpr int width{ 1920 };
    static constexpr int height{ 1080 };
    static constexpr int maxFramesInFlight{ 2 };

    GlfwGuard glfwGuard{};
    Window window{ width, height, "rasterizer" };
    glm::vec3 cameraPosition{ 0.0f, 0.0f, 2.0f };
    float cameraYaw{};
    float cameraPitch{};

    vk::raii::Context context{};
    vk::raii::Instance instance{ nullptr };
    vk::raii::DebugUtilsMessengerEXT debugMessenger{ nullptr };
    const std::vector<const char*> validationLayers{ "VK_LAYER_KHRONOS_validation" };
    vk::raii::SurfaceKHR surface{ nullptr };

    vk::raii::PhysicalDevice physicalDevice{ nullptr };
    vk::raii::Device device{ nullptr };

    std::vector<const char*> requiredDeviceExtension{ vk::KHRSwapchainExtensionName };
    std::uint32_t graphicsQueueFamily{};
    vk::raii::Queue graphicsQueue{ nullptr };

    vk::raii::SwapchainKHR swapchain{ nullptr };
    vk::Format swapchainImageFormat{ vk::Format::eUndefined };
    vk::Extent2D swapchainExtent{};
    std::vector<vk::Image> swapchainImages{}; // owned by the swapchain
    std::vector<vk::raii::ImageView> swapchainImageViews{};

    vk::raii::PipelineLayout pipelineLayout{ nullptr };
    vk::raii::Pipeline graphicsPipeline{ nullptr };

    struct FrameResources
    {
        vk::raii::CommandBuffer commandBuffer{ nullptr };
        vk::raii::Semaphore imageAvailable{ nullptr };
        vk::raii::Fence fence{ nullptr };
    };

    vk::raii::CommandPool commandPool{ nullptr };
    std::array<FrameResources, maxFramesInFlight> frames{};
    int currentFrame{};
    std::vector<vk::raii::Semaphore> renderFinished{};
};
