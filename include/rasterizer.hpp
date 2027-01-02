#pragma once

#include "camera.hpp"
#include "draw_order.hpp"
#include "glfw_guard.hpp"
#include "gpu_memory.hpp"
#include "mesh.hpp"
#include "window.hpp"

#include <vulkan/vulkan_raii.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

class Rasterizer
{
  public:
    explicit Rasterizer(const char* assetPath);
    ~Rasterizer();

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

    struct SampledTexture
    {
        Image image{};
        vk::raii::ImageView view{ nullptr };
        vk::raii::Sampler sampler{ nullptr };
        vk::raii::DescriptorSet descriptor{ nullptr };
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
    void createMeshBuffers(MeshData& mesh);
    void createTextures(std::vector<TextureData>& sources);
    SampledTexture uploadTexture(const TextureData& source);
    void createFrameResources();
    void createCameraDescriptors();
    void createPresentSemaphores();
    void initImGui();
    void initImGuiVulkan();
    void renderImGui();
    void updateCameraUniform(const Buffer& uniform) const;
    bool drawFrame();
    void recordCommandBuffer(const FrameResources& frame, std::uint32_t imageIndex) const;
    void recordDraw(const vk::raii::CommandBuffer& commandBuffer, const MeshDraw& draw, bool wireframe) const;
    static void transitionImage(const vk::raii::CommandBuffer& commandBuffer, const vk::ImageMemoryBarrier2& barrier);

#ifdef NDEBUG
    static constexpr bool enableValidationLayers{ false };
#else
    static constexpr bool enableValidationLayers{ true };
#endif

    static constexpr int width{ 1920 };
    static constexpr int height{ 1080 };
    static constexpr int maxFramesInFlight{ 2 };
    static constexpr VmaAllocationCreateFlags mappedUpload{
        VMA_ALLOCATION_CREATE_HOST_ACCESS_SEQUENTIAL_WRITE_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT
    };

    GlfwGuard glfwGuard{};
    Window window{ width, height, "rasterizer" };
    Camera camera{};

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
    vk::raii::Pipeline blendPipeline{ nullptr };
    vk::raii::Pipeline wireframePipeline{ nullptr };
    RenderMode renderMode{ RenderMode::Default };
    bool framerateUnlocked{};
    bool imguiInitialized{};
    float fps{};
    VkFormat imguiColorFormat{ VK_FORMAT_UNDEFINED };

    Buffer vertexBuffer{};
    Buffer indexBuffer{};
    std::vector<MeshDraw> draws{};
    std::vector<DrawOrderInfo> drawOrderInfo{};
    std::vector<Material> materials{};

    vk::raii::CommandPool commandPool{ nullptr };
    vk::raii::DescriptorPool textureDescriptorPool{ nullptr };
    std::vector<SampledTexture> textures{};
    vk::raii::DescriptorPool cameraDescriptorPool{ nullptr };
    std::array<FrameResources, maxFramesInFlight> frames{};
    int currentFrame{};
    std::vector<vk::raii::Semaphore> renderFinished{};
};
