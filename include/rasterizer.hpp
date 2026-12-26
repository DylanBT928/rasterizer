#pragma once

#include "glfw_guard.hpp"
#include "gltf_loader.hpp"
#include "gpu_memory.hpp"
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
    explicit Rasterizer(const char* assetPath);

    Rasterizer(const Rasterizer&) = delete;
    Rasterizer(Rasterizer&&) = delete;

    Rasterizer& operator=(const Rasterizer&) = delete;
    Rasterizer& operator=(Rasterizer&&) = delete;

    void run();

  private:
    enum class RenderMode
    {
        Default,
        Wireframe
    };

    struct Draw
    {
        DrawRange range;
        std::optional<vk::FrontFace> frontFace{};
    };

    struct DepthAttachment
    {
        DepthAttachment() : image{}, view{ nullptr }
        {
        }

        Image image;
        vk::raii::ImageView view;
    };

    struct FrameResources
    {
        vk::raii::CommandBuffer commandBuffer{ nullptr };
        vk::raii::Semaphore imageAvailable{ nullptr };
        vk::raii::Fence fence{ nullptr };
        Buffer cameraUniform{};
        vk::raii::DescriptorSet cameraDescriptor{ nullptr };
        std::optional<DepthAttachment> depth{};
    };

    void initVulkan(const char* assetPath);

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
    void createDepthAttachments();
    void recreateSwapchain();

    vk::raii::ShaderModule createShaderModule(const char* path) const;
    void createPipelineLayout();
    void createGraphicsPipelines();

    Buffer createBuffer(vk::DeviceSize size, vk::BufferUsageFlags usage, VmaAllocationCreateFlags flags = 0) const;
    vk::raii::CommandBuffer beginUpload() const;
    void finishUpload(const vk::raii::CommandBuffer& upload) const;
    Draw appendModel(const char* path, std::vector<Vertex>& vertices, std::vector<std::uint32_t>& indices,
                     std::vector<std::uint32_t>& wireframeIndices) const;
    void createMeshBuffers(const char* assetPath);
    void createTexture();
    void createFrameResources();
    void createCameraDescriptors();
    void createPresentSemaphores();
    void frameScene(const glm::vec3& lower, const glm::vec3& upper);
    void updateCamera(float deltaSeconds);
    void updateCameraUniform(const Buffer& uniform) const;
    bool drawFrame();
    void recordCommandBuffer(const FrameResources& frame, std::uint32_t imageIndex) const;
    static void transitionImage(const vk::raii::CommandBuffer& commandBuffer, const vk::ImageMemoryBarrier2& barrier);

#ifdef NDEBUG
    static constexpr bool enableValidationLayers{ false };
#else
    static constexpr bool enableValidationLayers{ true };
#endif

    static constexpr int width{ 1920 };
    static constexpr int height{ 1080 };
    static constexpr int maxFramesInFlight{ 2 };
    static constexpr float cameraSize{ 0.1f };
    static constexpr float verticalFovDegrees{ 60.0f };
    static constexpr VmaAllocationCreateFlags mappedUpload{
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT
    };

    GlfwGuard glfwGuard{};
    Window window{ width, height, "rasterizer" };
    glm::vec3 cameraPosition{ 0.0f, 0.0f, 1.5f * cameraSize };
    float cameraSceneSize{ cameraSize };
    float cameraFarPlane{ 100.0f * cameraSize };
    float cameraSpeedScale{ 1.0f };
    float cameraYaw{};
    float cameraPitch{};

    vk::raii::Context context{};
    vk::raii::Instance instance{ nullptr };
    vk::raii::DebugUtilsMessengerEXT debugMessenger{ nullptr };
    const std::vector<const char*> validationLayers{ "VK_LAYER_KHRONOS_validation" };
    vk::raii::SurfaceKHR surface{ nullptr };

    vk::raii::PhysicalDevice physicalDevice{ nullptr };
    vk::raii::Device device{ nullptr };
    Allocator allocator{ nullptr, vmaDestroyAllocator };

    std::vector<const char*> requiredDeviceExtension{ vk::KHRSwapchainExtensionName };
    std::uint32_t graphicsQueueFamily{};
    vk::raii::Queue graphicsQueue{ nullptr };

    vk::raii::SwapchainKHR swapchain{ nullptr };
    vk::Format swapchainImageFormat{ vk::Format::eUndefined };
    vk::Format depthFormat{ vk::Format::eUndefined };
    vk::Extent2D swapchainExtent{};
    std::vector<vk::Image> swapchainImages{}; // owned by the swapchain
    std::vector<vk::raii::ImageView> swapchainImageViews{};

    vk::raii::DescriptorSetLayout cameraDescriptorLayout{ nullptr };
    vk::raii::DescriptorSetLayout textureDescriptorLayout{ nullptr };
    vk::raii::PipelineLayout pipelineLayout{ nullptr };
    vk::raii::Pipeline graphicsPipeline{ nullptr };
    vk::raii::Pipeline wireframePipeline{ nullptr };
    RenderMode renderMode{ RenderMode::Default };
    bool framerateUnlocked{};

    Buffer vertexBuffer{};
    Buffer indexBuffer{};
    std::vector<Draw> draws{};

    vk::raii::CommandPool commandPool{ nullptr };
    Image textureImage{};
    vk::raii::ImageView textureView{ nullptr };
    vk::raii::Sampler textureSampler{ nullptr };
    vk::raii::DescriptorPool textureDescriptorPool{ nullptr };
    vk::raii::DescriptorSet textureDescriptor{ nullptr };
    vk::raii::DescriptorPool cameraDescriptorPool{ nullptr };
    std::array<FrameResources, maxFramesInFlight> frames{};
    int currentFrame{};
    std::vector<vk::raii::Semaphore> renderFinished{};
};
