#include "rasterizer.hpp"

#include <GLFW/glfw3.h>
#include <glm/common.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <stb_image.h>
#include <tiny_obj_loader.h>
#include <vulkan/vulkan_raii.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <print>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

Rasterizer::Rasterizer(const char* assetPath)
{
    cameraYaw = std::atan2(-cameraPosition.x, cameraPosition.z);
    cameraPitch = std::atan2(-cameraPosition.y, std::hypot(cameraPosition.x, cameraPosition.z));
    initVulkan(assetPath);
}

void Rasterizer::run()
{
    constexpr auto frameInterval{ std::chrono::duration_cast<std::chrono::steady_clock::duration>(
        std::chrono::duration<double>{ 1.0 / 60.0 }) };
    auto previousTime{ std::chrono::steady_clock::now() };
    auto fpsSampleStart{ previousTime };
    std::uint64_t framesPresented{};
    try
    {
        while (window.shouldClose() == false)
        {
            const auto frameStart{ std::chrono::steady_clock::now() };
            window.pollEvents();
            if (window.shouldClose() == false)
            {
                if (window.consumeRenderModeToggle())
                {
                    renderMode = renderMode == RenderMode::Default ? RenderMode::Wireframe : RenderMode::Default;
                }
                if (window.consumeFramerateToggle())
                {
                    framerateUnlocked = !framerateUnlocked;
                    recreateSwapchain();
                }
                const auto now{ std::chrono::steady_clock::now() };
                const auto elapsed{ std::chrono::duration<float>(now - previousTime).count() };
                previousTime = now;
                updateCamera(std::min(elapsed, 0.05f));
                if (drawFrame())
                {
                    ++framesPresented;
                }

                if (!framerateUnlocked)
                {
                    std::this_thread::sleep_until(frameStart + frameInterval);
                }
                const auto sampleEnd{ std::chrono::steady_clock::now() };
                const auto sampleSeconds{ std::chrono::duration<double>(sampleEnd - fpsSampleStart).count() };
                if (sampleSeconds >= 1.0)
                {
                    std::print("fps: {:.1f}\n", static_cast<double>(framesPresented) / sampleSeconds);
                    fpsSampleStart = sampleEnd;
                    framesPresented = 0;
                }
            }
        }
    }
    catch (...)
    {
        device.waitIdle();
        throw;
    }

    device.waitIdle();
}

void Rasterizer::updateCamera(float deltaSeconds)
{
    const float movementSpeed{ 2.0f * cameraSceneSize };
    constexpr float turnSpeed{ glm::radians(90.0f) };
    constexpr float pitchLimit{ glm::radians(89.0f) };

    const auto speedDirection{ static_cast<int>(window.isKeyDown(GLFW_KEY_EQUAL) || window.isKeyDown(GLFW_KEY_KP_ADD)) -
                               static_cast<int>(window.isKeyDown(GLFW_KEY_MINUS) || window.isKeyDown(GLFW_KEY_KP_SUBTRACT)) };
    cameraSpeedScale = std::clamp(cameraSpeedScale * std::exp(static_cast<float>(speedDirection) * deltaSeconds * 1.5f),
                                  0.25f, 3.0f);

    const auto axis{ [this](int positive, int negative)
                     {
                         return static_cast<float>(window.isKeyDown(positive)) -
                                static_cast<float>(window.isKeyDown(negative));
                     } };
    cameraYaw += axis(GLFW_KEY_RIGHT, GLFW_KEY_LEFT) * turnSpeed * deltaSeconds;
    cameraPitch = std::clamp(cameraPitch + axis(GLFW_KEY_UP, GLFW_KEY_DOWN) * turnSpeed * deltaSeconds,
                             -pitchLimit, pitchLimit);

    const glm::vec3 forward{ std::sin(cameraYaw), 0.0f, -std::cos(cameraYaw) };
    const glm::vec3 right{ std::cos(cameraYaw), 0.0f, std::sin(cameraYaw) };
    const glm::vec3 up{ 0.0f, 1.0f, 0.0f };
    const auto movement{ axis(GLFW_KEY_W, GLFW_KEY_S) * forward +
                         axis(GLFW_KEY_D, GLFW_KEY_A) * right +
                         axis(GLFW_KEY_SPACE, GLFW_KEY_LEFT_CONTROL) * up };
    if (glm::dot(movement, movement) > 0.0f)
    {
        cameraPosition += glm::normalize(movement) * movementSpeed * cameraSpeedScale * deltaSeconds;
    }
}

void Rasterizer::initVulkan(const char* assetPath)
{
    createInstance();
    setupDebugMessenger();
    createSurface();
    pickPhysicalDevice();
    createLogicalDevice();
    allocator = createAllocator(*instance, *physicalDevice, *device);
    createSwapchain();
    createImageViews();
    createDepthAttachments();
    window.consumeFramebufferResize();
    createPipelineLayout();
    createGraphicsPipelines();
    createFrameResources();
    createMeshBuffers(assetPath);
    createTexture();
    createCameraDescriptors();
}

void Rasterizer::createInstance()
{
    constexpr vk::ApplicationInfo appInfo{
        .pApplicationName = "hello triangle",
        .applicationVersion = VK_MAKE_VERSION(1, 0, 0),
        .pEngineName = "rasterizer",
        .engineVersion = VK_MAKE_VERSION(1, 0, 0),
        .apiVersion = vk::ApiVersion14
    };

    // get required layers
    std::vector<const char*> requiredLayers{};
    if (enableValidationLayers)
    {
        requiredLayers.assign(validationLayers.begin(), validationLayers.end());
    }

    // check if required layers are supported by the vulkan implementation
    auto layerProperties{ context.enumerateInstanceLayerProperties() };
    for (const char* requiredLayer : requiredLayers)
    {
        const bool layerUnsupported{
            std::ranges::none_of(layerProperties, [requiredLayer](const auto& layerProperty)
                                 { return std::strcmp(layerProperty.layerName, requiredLayer) == 0; })
        };

        if (layerUnsupported)
        {
            throw std::runtime_error("required layer not supported: " + std::string(requiredLayer));
        }
    }

    // get required extensions
    std::vector<const char*> requiredExtensions{ getRequiredInstanceExtensions() };

    // check if required extensions are supported by the vulkan implementation
    auto extensionProperties{ context.enumerateInstanceExtensionProperties() };
    for (const char* requiredExtension : requiredExtensions)
    {
        const bool extensionUnsupported{
            std::ranges::none_of(extensionProperties, [requiredExtension](const auto& extensionProperty)
                                 { return std::strcmp(extensionProperty.extensionName, requiredExtension) == 0; })
        };

        if (extensionUnsupported)
        {
            throw std::runtime_error("required extension not supported: " + std::string(requiredExtension));
        }
    }

    vk::InstanceCreateInfo createInfo{
        .pApplicationInfo = &appInfo,
        .enabledLayerCount = static_cast<std::uint32_t>(requiredLayers.size()),
        .ppEnabledLayerNames = requiredLayers.data(),
        .enabledExtensionCount = static_cast<std::uint32_t>(requiredExtensions.size()),
        .ppEnabledExtensionNames = requiredExtensions.data()
    };

    instance = vk::raii::Instance(context, createInfo);
}

std::vector<const char*> Rasterizer::getRequiredInstanceExtensions()
{
    std::uint32_t glfwExtensionCount{};
    auto glfwExtensions{ glfwGetRequiredInstanceExtensions(&glfwExtensionCount) };

    if (glfwExtensions == nullptr)
    {
        throw std::runtime_error("failed to get required glfw extensions");
    }

    std::vector<const char*> extensions(glfwExtensions, glfwExtensions + glfwExtensionCount);

    if (enableValidationLayers)
    {
        extensions.push_back(vk::EXTDebugUtilsExtensionName);
    }

    return extensions;
}

void Rasterizer::setupDebugMessenger()
{
    if (enableValidationLayers == false)
    {
        return;
    }

    vk::DebugUtilsMessageSeverityFlagsEXT messageSeverityFlags(vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
                                                               vk::DebugUtilsMessageSeverityFlagBitsEXT::eError);
    vk::DebugUtilsMessageTypeFlagsEXT messageTypeFlags(vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
                                                       vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance |
                                                       vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation);

    vk::DebugUtilsMessengerCreateInfoEXT messengerCreateInfoFlags{ .messageSeverity = messageSeverityFlags,
                                                                   .messageType = messageTypeFlags,
                                                                   .pfnUserCallback = &debugCallback };

    debugMessenger = instance.createDebugUtilsMessengerEXT(messengerCreateInfoFlags);
}

VKAPI_ATTR vk::Bool32 VKAPI_CALL Rasterizer::debugCallback(vk::DebugUtilsMessageSeverityFlagBitsEXT severity,
                                                           vk::DebugUtilsMessageTypeFlagsEXT type,
                                                           const vk::DebugUtilsMessengerCallbackDataEXT* pCallbackData,
                                                           void* pUserData)
{
    (void)pUserData; // unused but required by vulkan's debug callback signature

    // only log warnings and errors
    if (severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning ||
        severity == vk::DebugUtilsMessageSeverityFlagBitsEXT::eError)
    {
        std::print(stderr, "validation layer: type {} msg: {}\n", to_string(type), pCallbackData->pMessage);
    }

    return vk::False;
}

void Rasterizer::createSurface()
{
    VkSurfaceKHR createdSurface;

    if (glfwCreateWindowSurface(*instance, window.nativeHandle(), nullptr, &createdSurface) != VK_SUCCESS)
    {
        throw std::runtime_error("failed to create window surface");
    }

    surface = vk::raii::SurfaceKHR(instance, createdSurface);
}

void Rasterizer::pickPhysicalDevice()
{
    auto physicalDevices{ vk::raii::PhysicalDevices(instance) };
    if (physicalDevices.empty())
    {
        throw std::runtime_error("failed to find gpus with vulkan support");
    }

    // use an ordered map to sort candidates by increasing score
    std::multimap<int, vk::raii::PhysicalDevice> candidates{};

    for (const auto& pd : physicalDevices)
    {
        auto deviceProperties{ pd.getProperties() };
        std::uint32_t score{};

        // check if each device is suitable for the operations we want to perform
        if (isPhysicalDeviceSuitable(pd) == false)
        {
            continue;
        }

        // discrete gpus have a significant performance advantage
        if (deviceProperties.deviceType == vk::PhysicalDeviceType::eDiscreteGpu)
        {
            score += 1000;
        }

        // maximum possible size of textures affect graphics quality
        score += deviceProperties.limits.maxImageDimension2D;

        candidates.insert(std::pair{ score, pd });
    }

    // check if the best candidate is suitable
    if (candidates.empty() == false && candidates.rbegin()->first > 0)
    {
        physicalDevice = candidates.rbegin()->second;
    }
    else
    {
        throw std::runtime_error("failed to find a suitable gpu");
    }
}

bool Rasterizer::isPhysicalDeviceSuitable(const vk::raii::PhysicalDevice& pd)
{
    // require support for vulkan 1.3+
    auto deviceProperties{ pd.getProperties() };
    bool supportsVulkan1_3{ deviceProperties.apiVersion >= vk::ApiVersion13 };

    // each required device extension must be supported
    auto availableDeviceExtensions{ pd.enumerateDeviceExtensionProperties() };
    auto supportsExtension{
        [&availableDeviceExtensions](const auto& requiredName)
        {
            return std::ranges::any_of(availableDeviceExtensions, [requiredName](const auto& extension)
                                       { return std::strcmp(extension.extensionName, requiredName) == 0; });
        }
    };

    if (supportsVulkan1_3 == false ||
        std::ranges::all_of(requiredDeviceExtension, supportsExtension) == false ||
        findGraphicsPresentQueue(pd) == std::nullopt)
    {
        return false;
    }

    const auto capabilities{ pd.getSurfaceCapabilitiesKHR(*surface) };
    if ((capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eColorAttachment) == vk::ImageUsageFlags{} ||
        pd.getSurfaceFormatsKHR(*surface).empty() || pd.getSurfacePresentModesKHR(*surface).empty())
    {
        return false;
    }

    // each optionally supported required features must be supported
    auto features{ pd.template getFeatures2<vk::PhysicalDeviceFeatures2,
                                            vk::PhysicalDeviceVulkan11Features,
                                            vk::PhysicalDeviceVulkan13Features>() };
    const auto& features13{ features.get<vk::PhysicalDeviceVulkan13Features>() };
    bool supportsRequiredFeatures{ features.get<vk::PhysicalDeviceVulkan11Features>().shaderDrawParameters &&
                                   features13.synchronization2 && features13.dynamicRendering };

    return supportsRequiredFeatures;
}

std::optional<std::uint32_t> Rasterizer::findGraphicsPresentQueue(const vk::raii::PhysicalDevice& pd) const
{
    const auto queueFamilies{ pd.getQueueFamilyProperties() };
    for (std::uint32_t index{}; index < queueFamilies.size(); ++index)
    {
        const auto& family{ queueFamilies[index] };
        if (family.queueCount > 0 && (family.queueFlags & vk::QueueFlagBits::eGraphics) &&
            pd.getSurfaceSupportKHR(index, *surface))
        {
            return index;
        }
    }

    return std::nullopt;
}

void Rasterizer::createLogicalDevice()
{
    const auto queueIndex{ findGraphicsPresentQueue(physicalDevice) };
    if (queueIndex == std::nullopt)
    {
        throw std::runtime_error("could not find a queue that supports both graphics and presentation");
    }
    graphicsQueueFamily = *queueIndex;

    // create structure chain for features
    vk::StructureChain<vk::PhysicalDeviceFeatures2,
                       vk::PhysicalDeviceVulkan11Features,
                       vk::PhysicalDeviceVulkan13Features,
                       vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>
        featureChain{
            {},                               // vk::PhysicalDeviceFeatures2 (empty for now)
            { .shaderDrawParameters = true }, // enable shader draw parameters from vulkan 1.1
            { .synchronization2 = true, .dynamicRendering = true },
            { .extendedDynamicState = true } // enable extended dynamic state
        };

    // assign priority to influence the scheduling of command buffer execution
    float queuePriority{ 0.5f };

    // specify the number of queues we want for a single queue family
    vk::DeviceQueueCreateInfo deviceQueueCreateInfo{
        .queueFamilyIndex = graphicsQueueFamily,
        .queueCount = 1,
        .pQueuePriorities = &queuePriority
    };

    vk::DeviceCreateInfo deviceCreateInfo{
        .pNext = &featureChain.get<vk::PhysicalDeviceFeatures2>(), // retrieves reference to the first structure in the chain
        .queueCreateInfoCount = 1,
        .pQueueCreateInfos = &deviceQueueCreateInfo,
        .enabledExtensionCount = static_cast<std::uint32_t>(requiredDeviceExtension.size()),
        .ppEnabledExtensionNames = requiredDeviceExtension.data()
    };

    device = vk::raii::Device(physicalDevice, deviceCreateInfo);
    graphicsQueue = vk::raii::Queue(device, graphicsQueueFamily, 0);
}

void Rasterizer::createSwapchain()
{
    const auto capabilities{ physicalDevice.getSurfaceCapabilitiesKHR(*surface) };
    const auto formats{ physicalDevice.getSurfaceFormatsKHR(*surface) };
    const auto presentModes{ physicalDevice.getSurfacePresentModesKHR(*surface) };
    if (formats.empty() || presentModes.empty() ||
        (capabilities.supportedUsageFlags & vk::ImageUsageFlagBits::eColorAttachment) == vk::ImageUsageFlags{})
    {
        throw std::runtime_error("surface does not support a color-attachment swapchain");
    }

    const auto preferredFormat{ std::ranges::find_if(formats, [](const auto& format)
                                                     { return format.format == vk::Format::eB8G8R8A8Srgb &&
                                                              format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear; }) };
    const auto surfaceFormat{ preferredFormat != formats.end() ? *preferredFormat : formats.front() };
    const auto presentMode{ framerateUnlocked &&
                                    std::ranges::find(presentModes, vk::PresentModeKHR::eImmediate) != presentModes.end()
                                ? vk::PresentModeKHR::eImmediate
                            : std::ranges::find(presentModes, vk::PresentModeKHR::eMailbox) != presentModes.end()
                                ? vk::PresentModeKHR::eMailbox
                                : vk::PresentModeKHR::eFifo };

    auto extent{ capabilities.currentExtent };
    if (extent.width == std::numeric_limits<std::uint32_t>::max())
    {
        int framebufferWidth{}, framebufferHeight{};
        glfwGetFramebufferSize(window.nativeHandle(), &framebufferWidth, &framebufferHeight);
        if (framebufferWidth <= 0 || framebufferHeight <= 0)
        {
            throw std::runtime_error("cannot create swapchain with an empty framebuffer");
        }

        extent.width = std::clamp(static_cast<std::uint32_t>(framebufferWidth),
                                  capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(static_cast<std::uint32_t>(framebufferHeight),
                                   capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0)
    {
        throw std::runtime_error("cannot create swapchain with an empty surface extent");
    }

    auto imageCount{ capabilities.minImageCount };
    if (capabilities.maxImageCount == 0 || imageCount < capabilities.maxImageCount)
    {
        ++imageCount;
    }

    constexpr std::array alphaModes{ vk::CompositeAlphaFlagBitsKHR::eOpaque,
                                     vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
                                     vk::CompositeAlphaFlagBitsKHR::ePostMultiplied,
                                     vk::CompositeAlphaFlagBitsKHR::eInherit };
    const auto compositeAlpha{ std::ranges::find_if(alphaModes, [&capabilities](auto mode)
                                                    { return bool(capabilities.supportedCompositeAlpha & mode); }) };
    if (compositeAlpha == alphaModes.end())
    {
        throw std::runtime_error("surface has no supported composite alpha mode");
    }

    const vk::SwapchainCreateInfoKHR createInfo{
        .surface = *surface,
        .minImageCount = imageCount,
        .imageFormat = surfaceFormat.format,
        .imageColorSpace = surfaceFormat.colorSpace,
        .imageExtent = extent,
        .imageArrayLayers = 1,
        .imageUsage = vk::ImageUsageFlagBits::eColorAttachment,
        .imageSharingMode = vk::SharingMode::eExclusive,
        .preTransform = capabilities.currentTransform,
        .compositeAlpha = *compositeAlpha,
        .presentMode = presentMode,
        .clipped = vk::True,
        .oldSwapchain = *swapchain
    };

    swapchain = device.createSwapchainKHR(createInfo);
    swapchainImageFormat = surfaceFormat.format;
    swapchainExtent = extent;
    swapchainImages = swapchain.getImages();
}

void Rasterizer::createImageViews()
{
    swapchainImageViews.reserve(swapchainImages.size());
    for (const auto image : swapchainImages)
    {
        const vk::ImageViewCreateInfo createInfo{
            .image = image,
            .viewType = vk::ImageViewType::e2D,
            .format = swapchainImageFormat,
            .subresourceRange = { .aspectMask = vk::ImageAspectFlagBits::eColor,
                                  .levelCount = 1,
                                  .layerCount = 1 }
        };
        swapchainImageViews.emplace_back(device.createImageView(createInfo));
    }
}

void Rasterizer::createDepthAttachments()
{
    for (const auto format : { vk::Format::eD32Sfloat, vk::Format::eD16Unorm })
    {
        const auto features{ physicalDevice.getFormatProperties(format).optimalTilingFeatures };
        if ((features & vk::FormatFeatureFlagBits::eDepthStencilAttachment) != vk::FormatFeatureFlags{})
        {
            depthFormat = format;
            break;
        }
    }
    if (depthFormat == vk::Format::eUndefined)
    {
        throw std::runtime_error("no supported depth attachment format");
    }

    const vk::ImageCreateInfo imageInfo{
        .imageType = vk::ImageType::e2D,
        .format = depthFormat,
        .extent = { .width = swapchainExtent.width, .height = swapchainExtent.height, .depth = 1 },
        .mipLevels = 1,
        .arrayLayers = 1,
        .samples = vk::SampleCountFlagBits::e1,
        .tiling = vk::ImageTiling::eOptimal,
        .usage = vk::ImageUsageFlagBits::eDepthStencilAttachment
    };
    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;

    for (auto& frame : frames)
    {
        auto& depth{ frame.depth.emplace() };
        depth.image = Image{ allocator.get(), imageInfo, allocationInfo };
        depth.view = device.createImageView({ .image = depth.image.get(),
                                              .viewType = vk::ImageViewType::e2D,
                                              .format = depthFormat,
                                              .subresourceRange = { .aspectMask = vk::ImageAspectFlagBits::eDepth, .levelCount = 1, .layerCount = 1 } });
    }
}

void Rasterizer::recreateSwapchain()
{
    int framebufferWidth{};
    int framebufferHeight{};
    glfwGetFramebufferSize(window.nativeHandle(), &framebufferWidth, &framebufferHeight);
    while ((framebufferWidth == 0 || framebufferHeight == 0) && window.shouldClose() == false)
    {
        glfwWaitEvents();
        glfwGetFramebufferSize(window.nativeHandle(), &framebufferWidth, &framebufferHeight);
    }

    if (window.shouldClose())
    {
        return;
    }

    device.waitIdle();
    renderFinished.clear();
    swapchainImageViews.clear();

    const auto oldFormat{ swapchainImageFormat };
    const auto oldDepthFormat{ depthFormat };

    createSwapchain();
    createImageViews();
    createDepthAttachments();
    window.consumeFramebufferResize();
    createPresentSemaphores();
    if (swapchainImageFormat != oldFormat || depthFormat != oldDepthFormat)
    {
        createGraphicsPipelines();
    }
}

vk::raii::ShaderModule Rasterizer::createShaderModule(const char* path) const
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (file.is_open() == false)
    {
        throw std::runtime_error("failed to open shader: " + std::string(path));
    }

    constexpr auto wordSize{ static_cast<std::streamsize>(sizeof(std::uint32_t)) };
    const auto byteCount{ static_cast<std::streamoff>(file.tellg()) };
    if (byteCount <= 0 || byteCount % wordSize != 0 ||
        byteCount > std::numeric_limits<std::streamsize>::max())
    {
        throw std::runtime_error("invalid SPIR-V file size: " + std::string(path));
    }

    // required by vulkan to store bytecode as aligned 32-bit words
    std::vector<std::uint32_t> code(static_cast<std::size_t>(byteCount / wordSize));
    file.seekg(0);
    file.read(reinterpret_cast<char*>(code.data()), static_cast<std::streamsize>(byteCount));
    if (file.fail())
    {
        throw std::runtime_error("failed to read shader: " + std::string(path));
    }

    const vk::ShaderModuleCreateInfo createInfo{
        .codeSize = code.size() * sizeof(std::uint32_t),
        .pCode = code.data()
    };
    return device.createShaderModule(createInfo);
}

void Rasterizer::createPipelineLayout()
{
    constexpr vk::DescriptorSetLayoutBinding cameraBinding{
        .binding = 0,
        .descriptorType = vk::DescriptorType::eUniformBuffer,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eVertex
    };
    cameraDescriptorLayout = device.createDescriptorSetLayout({ .bindingCount = 1,
                                                                .pBindings = &cameraBinding });
    constexpr vk::DescriptorSetLayoutBinding textureBinding{
        .binding = 0,
        .descriptorType = vk::DescriptorType::eCombinedImageSampler,
        .descriptorCount = 1,
        .stageFlags = vk::ShaderStageFlagBits::eFragment
    };
    textureDescriptorLayout = device.createDescriptorSetLayout({ .bindingCount = 1, .pBindings = &textureBinding });
    const std::array layouts{ *cameraDescriptorLayout, *textureDescriptorLayout };
    static_assert(sizeof(glm::mat4) == 16 * sizeof(float));
    constexpr vk::PushConstantRange worldMatrix{
        .stageFlags = vk::ShaderStageFlagBits::eVertex, .size = sizeof(glm::mat4)
    };
    pipelineLayout = device.createPipelineLayout({ .setLayoutCount = static_cast<std::uint32_t>(layouts.size()),
                                                   .pSetLayouts = layouts.data(),
                                                   .pushConstantRangeCount = 1,
                                                   .pPushConstantRanges = &worldMatrix });
}

void Rasterizer::createGraphicsPipelines()
{
    const auto shaderModule{ createShaderModule(RASTERIZER_SHADER_PATH) };
    std::array shaderStages{
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex, .module = *shaderModule, .pName = "vertMain" },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment, .module = *shaderModule, .pName = "fragMain" }
    };

    constexpr vk::VertexInputBindingDescription vertexBinding{
        .binding = 0, .stride = sizeof(Vertex), .inputRate = vk::VertexInputRate::eVertex
    };
    constexpr std::array vertexAttributes{
        vk::VertexInputAttributeDescription{
            .location = 0, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(Vertex, position) },
        vk::VertexInputAttributeDescription{
            .location = 1, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(Vertex, color) },
        vk::VertexInputAttributeDescription{
            .location = 2, .binding = 0, .format = vk::Format::eR32G32Sfloat, .offset = offsetof(Vertex, uv) },
        vk::VertexInputAttributeDescription{
            .location = 3, .binding = 0, .format = vk::Format::eR32Uint, .offset = offsetof(Vertex, textured) }
    };
    vk::PipelineVertexInputStateCreateInfo vertexInput{
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vertexBinding,
        .vertexAttributeDescriptionCount = static_cast<std::uint32_t>(vertexAttributes.size()),
        .pVertexAttributeDescriptions = vertexAttributes.data()
    };
    vk::PipelineInputAssemblyStateCreateInfo inputAssembly{
        .topology = vk::PrimitiveTopology::eTriangleList,
        .primitiveRestartEnable = vk::False
    };

    constexpr std::array dynamicStates{ vk::DynamicState::eViewport, vk::DynamicState::eScissor,
                                        vk::DynamicState::eCullMode, vk::DynamicState::eFrontFace };
    const vk::PipelineDynamicStateCreateInfo dynamicState{
        .dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size()),
        .pDynamicStates = dynamicStates.data()
    };
    constexpr vk::PipelineViewportStateCreateInfo viewportState{ .viewportCount = 1, .scissorCount = 1 };

    constexpr vk::PipelineRasterizationStateCreateInfo rasterization{
        .depthClampEnable = vk::False,
        .rasterizerDiscardEnable = vk::False,
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eNone,
        .frontFace = vk::FrontFace::eClockwise,
        .depthBiasEnable = vk::False,
        .lineWidth = 1.0f
    };
    constexpr vk::PipelineMultisampleStateCreateInfo multisampling{
        .rasterizationSamples = vk::SampleCountFlagBits::e1,
        .sampleShadingEnable = vk::False
    };
    constexpr vk::PipelineColorBlendAttachmentState colorAttachment{
        .blendEnable = vk::False,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
    };
    const vk::PipelineColorBlendStateCreateInfo colorBlending{
        .logicOpEnable = vk::False,
        .attachmentCount = 1,
        .pAttachments = &colorAttachment
    };
    constexpr vk::PipelineDepthStencilStateCreateInfo depthState{
        .depthTestEnable = vk::True,
        .depthWriteEnable = vk::True,
        .depthCompareOp = vk::CompareOp::eLess
    };

    const vk::StructureChain<vk::GraphicsPipelineCreateInfo, vk::PipelineRenderingCreateInfo> pipelineInfo{
        { .stageCount = static_cast<std::uint32_t>(shaderStages.size()),
          .pStages = shaderStages.data(),
          .pVertexInputState = &vertexInput,
          .pInputAssemblyState = &inputAssembly,
          .pViewportState = &viewportState,
          .pRasterizationState = &rasterization,
          .pMultisampleState = &multisampling,
          .pDepthStencilState = &depthState,
          .pColorBlendState = &colorBlending,
          .pDynamicState = &dynamicState,
          .layout = *pipelineLayout,
          .renderPass = nullptr },
        { .colorAttachmentCount = 1, .pColorAttachmentFormats = &swapchainImageFormat, .depthAttachmentFormat = depthFormat }
    };

    graphicsPipeline = device.createGraphicsPipeline(nullptr, pipelineInfo.get<vk::GraphicsPipelineCreateInfo>());

    shaderStages[0].pName = "wireframeVertMain";
    shaderStages[1].pName = "wireframeFragMain";
    vertexInput.vertexAttributeDescriptionCount = 1; // The wireframe shader only needs positions.
    inputAssembly.topology = vk::PrimitiveTopology::eLineList;
    wireframePipeline = device.createGraphicsPipeline(nullptr, pipelineInfo.get<vk::GraphicsPipelineCreateInfo>());
}

Buffer Rasterizer::createBuffer(vk::DeviceSize size, vk::BufferUsageFlags usage, VmaAllocationCreateFlags flags) const
{
    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.flags = flags;
    allocationInfo.usage = flags == 0 ? VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE : VMA_MEMORY_USAGE_AUTO;
    return { allocator.get(), { .size = size, .usage = usage, .sharingMode = vk::SharingMode::eExclusive }, allocationInfo };
}

vk::raii::CommandBuffer Rasterizer::beginUpload() const
{
    auto commands{ device.allocateCommandBuffers({ .commandPool = *commandPool, .level = vk::CommandBufferLevel::ePrimary, .commandBufferCount = 1 }) };
    auto upload{ std::move(commands.front()) };
    upload.begin({ .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit });
    return upload;
}

void Rasterizer::finishUpload(const vk::raii::CommandBuffer& upload) const
{
    upload.end();
    const auto uploadFence{ device.createFence(vk::FenceCreateInfo{}) };
    const vk::CommandBufferSubmitInfo commandInfo{ .commandBuffer = *upload };
    graphicsQueue.submit2(vk::SubmitInfo2{ .commandBufferInfoCount = 1, .pCommandBufferInfos = &commandInfo }, *uploadFence);

    // caller keeps the staging buffer and command buffer alive until submission finishes
    constexpr auto timeout{ std::numeric_limits<std::uint64_t>::max() };
    while (device.waitForFences(*uploadFence, vk::True, timeout) == vk::Result::eTimeout);
}

Rasterizer::Draw Rasterizer::appendModel(const char* path, std::vector<Vertex>& vertices,
                                         std::vector<std::uint32_t>& indices,
                                         std::vector<std::uint32_t>& wireframeIndices) const
{
    tinyobj::attrib_t attributes{};
    std::vector<tinyobj::shape_t> shapes{};
    std::vector<tinyobj::material_t> materials{};
    std::string warning{};
    std::string error{};
    const auto materialDirectory{ std::filesystem::path(path).parent_path().string() };
    if (tinyobj::LoadObj(&attributes, &shapes, &materials, &warning, &error, path, materialDirectory.c_str()) == false)
    {
        throw std::runtime_error(std::format("failed to load obj '{}': {}", path, error));
    }
    if (warning.empty() == false)
    {
        std::print(stderr, "obj warning ({}): {}\n", path, warning);
    }

    const auto vertexCount{ attributes.vertices.size() / 3 };
    const auto texcoordCount{ attributes.texcoords.size() / 2 };
    constexpr auto maxCount{ std::numeric_limits<std::uint32_t>::max() };
    if (vertexCount == 0)
    {
        throw std::runtime_error(std::format("obj '{}' has no vertices", path));
    }
    const auto positionAt{ [&attributes](std::size_t index)
                           {
                               const auto base{ 3 * index };
                               return glm::vec3{ attributes.vertices[base], attributes.vertices[base + 1],
                                                 attributes.vertices[base + 2] };
                           } };
    auto lower{ glm::vec3(std::numeric_limits<float>::max()) };
    auto upper{ glm::vec3(std::numeric_limits<float>::lowest()) };
    for (std::size_t i{}; i < vertexCount; ++i)
    {
        const auto position{ positionAt(i) };
        if (std::isfinite(position.x) == false || std::isfinite(position.y) == false || std::isfinite(position.z) == false)
        {
            throw std::runtime_error(std::format("obj '{}' has a non-finite vertex position", path));
        }
        lower = glm::min(lower, position);
        upper = glm::max(upper, position);
    }

    const auto extent{ upper - lower };
    const auto longestSide{ std::max({ extent.x, extent.y, extent.z }) };
    if (longestSide <= 0.0f || std::isfinite(longestSide) == false)
    {
        throw std::runtime_error(std::format("obj '{}' has unsupported bounds", path));
    }
    const auto center{ lower + extent * 0.5f };

    const auto firstIndex{ indices.size() };
    const auto firstWireIndex{ wireframeIndices.size() };
    // obj position can have different UVs on either side of a seam
    std::map<std::pair<int, int>, std::uint32_t> verticesByIndex{};
    std::set<std::pair<int, int>> wireframeEdges{};
    for (const auto& shape : shapes)
    {
        const auto& mesh{ shape.mesh };
        if (std::ranges::any_of(mesh.num_face_vertices, [](auto count)
                                { return count != 3; }))
        {
            throw std::runtime_error(std::format("obj '{}' contains a face that could not be triangulated", path));
        }
        if (mesh.indices.size() > maxCount - indices.size())
        {
            throw std::runtime_error(std::format("obj '{}' exceeds the index limit", path));
        }
        for (std::size_t i{}; i < mesh.indices.size(); i += 3)
        {
            const std::span triangle{ mesh.indices.data() + i, 3 };
            bool textured{ true };
            for (const auto& index : triangle)
            {
                if (index.vertex_index < 0 || static_cast<std::size_t>(index.vertex_index) >= vertexCount)
                {
                    throw std::runtime_error(std::format("obj '{}' references an invalid vertex", path));
                }
                if (index.texcoord_index == -1)
                {
                    textured = false;
                }
                else if (index.texcoord_index < 0 || static_cast<std::size_t>(index.texcoord_index) >= texcoordCount)
                {
                    throw std::runtime_error(std::format("obj '{}' references an invalid texture coordinate", path));
                }
            }

            // partially mapped triangle uses vertex colors for all three corners
            const auto triangleStart{ indices.size() };
            for (const auto& index : triangle)
            {
                const int uvIndex{ textured ? index.texcoord_index : -1 };
                const auto [entry, inserted]{ verticesByIndex.try_emplace(
                    std::pair{ index.vertex_index, uvIndex }, static_cast<std::uint32_t>(vertices.size())) };
                if (inserted)
                {
                    if (vertices.size() >= maxCount)
                    {
                        throw std::runtime_error(std::format("obj '{}' exceeds the vertex limit", path));
                    }
                    const auto positionIndex{ static_cast<std::size_t>(index.vertex_index) };
                    glm::vec3 color{ 1.0f };
                    if (attributes.colors.size() == attributes.vertices.size())
                    {
                        const auto base{ 3 * positionIndex };
                        color = { attributes.colors[base], attributes.colors[base + 1], attributes.colors[base + 2] };
                    }
                    glm::vec2 uv{ 0.0f };
                    if (textured)
                    {
                        const auto base{ 2 * static_cast<std::size_t>(uvIndex) };
                        // obj v starts at the bottom and stb_image decodes the top row first
                        uv = { attributes.texcoords[base], 1.0f - attributes.texcoords[base + 1] };
                        if (std::isfinite(uv.x) == false || std::isfinite(uv.y) == false)
                        {
                            throw std::runtime_error(std::format("obj '{}' has a nonfinite texture coordinate", path));
                        }
                    }
                    vertices.push_back({ (positionAt(positionIndex) - center) / longestSide, color, uv,
                                         static_cast<std::uint32_t>(textured) });
                }
                indices.push_back(entry->second);
            }

            // key each undirected edge by obj positions so UV splits are not duplicated
            for (std::size_t corner{}; corner < triangle.size(); ++corner)
            {
                const auto next{ (corner + 1) % triangle.size() };
                const auto [low, high]{ std::minmax(triangle[corner].vertex_index, triangle[next].vertex_index) };
                if (wireframeEdges.emplace(low, high).second)
                {
                    wireframeIndices.push_back(indices[triangleStart + corner]);
                    wireframeIndices.push_back(indices[triangleStart + next]);
                }
            }
        }
    }
    if (indices.size() == firstIndex)
    {
        throw std::runtime_error(std::format("obj '{}' has no faces", path));
    }

    // signed volume identifies the global winding of a consistently oriented shell
    // near-zero volume (like a flat model) has no reliable orientation so keep it two-sided
    double signedVolume{};
    double absoluteVolume{};
    for (std::size_t i{ firstIndex }; i < indices.size(); i += 3)
    {
        const glm::dvec3 a{ vertices[indices[i]].position };
        const glm::dvec3 b{ vertices[indices[i + 1]].position };
        const glm::dvec3 c{ vertices[indices[i + 2]].position };
        const double volume{ glm::dot(a, glm::cross(b, c)) };
        signedVolume += volume;
        absoluteVolume += std::abs(volume);
    }
    std::optional<vk::FrontFace> frontFace{};
    if (absoluteVolume > 0.0 && std::abs(signedVolume) > absoluteVolume * 1e-6)
    {
        frontFace = signedVolume > 0.0 ? vk::FrontFace::eCounterClockwise : vk::FrontFace::eClockwise;
    }
    return { { static_cast<std::uint32_t>(firstIndex),
               static_cast<std::uint32_t>(indices.size() - firstIndex),
               static_cast<std::uint32_t>(firstWireIndex),
               static_cast<std::uint32_t>(wireframeIndices.size() - firstWireIndex) },
             frontFace };
}

void Rasterizer::createMeshBuffers(const char* assetPath)
{
    std::vector<Vertex> vertices{};
    std::vector<std::uint32_t> indices{};
    std::vector<std::uint32_t> wireframeIndices{};
    const auto extension{ std::filesystem::path(assetPath).extension() };
    if (extension == ".obj")
    {
        draws.push_back(appendModel(assetPath, vertices, indices, wireframeIndices));
    }
    else
    {
        auto scene{ appendGltf(assetPath, extension == ".glb", vertices, indices, wireframeIndices) };
        draws.reserve(scene.draws.size());
        for (const auto& range : scene.draws)
        {
            draws.push_back({ range, std::nullopt });
        }
        frameScene(scene.lower, scene.upper);
    }

    if (wireframeIndices.size() > std::numeric_limits<std::uint32_t>::max() - indices.size())
    {
        throw std::runtime_error("mesh exceeds the combined triangle and wireframe index limit");
    }

    const auto vertexBytes{ vertices.size() * sizeof(Vertex) };

    // wireframe indices follow the triangle indices in the same buffer
    for (auto& draw : draws)
    {
        draw.range.firstWireIndex += static_cast<std::uint32_t>(indices.size());
    }

    const auto triangleBytes{ indices.size() * sizeof(indices[0]) };
    const auto wireframeBytes{ wireframeIndices.size() * sizeof(wireframeIndices[0]) };
    const auto indexBytes{ triangleBytes + wireframeBytes };

    const auto staging{ createBuffer(vertexBytes + indexBytes, vk::BufferUsageFlagBits::eTransferSrc, mappedUpload) };
    auto* data{ static_cast<std::byte*>(staging.mappedData()) };
    std::memcpy(data, vertices.data(), vertexBytes);
    std::memcpy(data + vertexBytes, indices.data(), triangleBytes);
    std::memcpy(data + vertexBytes + triangleBytes, wireframeIndices.data(), wireframeBytes);
    staging.flush();

    vertexBuffer = createBuffer(vertexBytes, vk::BufferUsageFlagBits::eTransferDst | vk::BufferUsageFlagBits::eVertexBuffer);
    indexBuffer = createBuffer(indexBytes, vk::BufferUsageFlagBits::eTransferDst | vk::BufferUsageFlagBits::eIndexBuffer);

    const auto upload{ beginUpload() };
    upload.copyBuffer(staging.get(), vertexBuffer.get(), vk::BufferCopy{ .size = vertexBytes });
    upload.copyBuffer(staging.get(), indexBuffer.get(), vk::BufferCopy{ .srcOffset = vertexBytes, .size = indexBytes });

    constexpr vk::MemoryBarrier2 inputBarrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
        .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eVertexInput,
        .dstAccessMask = vk::AccessFlagBits2::eVertexAttributeRead | vk::AccessFlagBits2::eIndexRead
    };
    upload.pipelineBarrier2({ .memoryBarrierCount = 1, .pMemoryBarriers = &inputBarrier });
    finishUpload(upload);
}

void Rasterizer::createTexture()
{
    int imageWidth{}, imageHeight{};
    const std::unique_ptr<stbi_uc, decltype(&stbi_image_free)> pixels{
        stbi_load(RASTERIZER_TEXTURE_PATH, &imageWidth, &imageHeight, nullptr, STBI_rgb_alpha), stbi_image_free
    };
    if (pixels == nullptr)
    {
        throw std::runtime_error(std::format("failed to decode texture '{}': {}", RASTERIZER_TEXTURE_PATH,
                                             stbi_failure_reason()));
    }
    const auto maxDimension{ physicalDevice.getProperties().limits.maxImageDimension2D };
    if (imageWidth <= 0 || imageHeight <= 0 ||
        static_cast<std::uint32_t>(imageWidth) > maxDimension || static_cast<std::uint32_t>(imageHeight) > maxDimension)
    {
        throw std::runtime_error(std::format("unsupported dimensions for texture '{}'", RASTERIZER_TEXTURE_PATH));
    }
    const auto byteCount{ static_cast<std::size_t>(imageWidth) * imageHeight * STBI_rgb_alpha };
    auto staging{ createBuffer(byteCount, vk::BufferUsageFlagBits::eTransferSrc, mappedUpload) };
    std::memcpy(staging.mappedData(), pixels.get(), byteCount);
    staging.flush();

    constexpr auto format{ vk::Format::eR8G8B8A8Srgb };
    const vk::Extent3D extent{ static_cast<std::uint32_t>(imageWidth), static_cast<std::uint32_t>(imageHeight), 1 };
    const auto features{ physicalDevice.getFormatProperties(format).optimalTilingFeatures };
    constexpr auto linearFilter{ vk::FormatFeatureFlagBits::eSampledImageFilterLinear };
    constexpr auto blitFeatures{ vk::FormatFeatureFlagBits::eBlitSrc | vk::FormatFeatureFlagBits::eBlitDst | linearFilter };
    const auto mipLevels{ (features & blitFeatures) == blitFeatures ? std::bit_width(std::max(extent.width, extent.height))
                                                                    : 1u };
    auto usage{ vk::ImageUsageFlagBits::eTransferDst | vk::ImageUsageFlagBits::eSampled };
    if (mipLevels > 1)
    {
        usage |= vk::ImageUsageFlagBits::eTransferSrc;
    }
    const vk::ImageSubresourceRange colorRange{
        .aspectMask = vk::ImageAspectFlagBits::eColor, .levelCount = mipLevels, .layerCount = 1
    };
    VmaAllocationCreateInfo allocationInfo{};
    allocationInfo.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    textureImage = Image{ allocator.get(),
                          { .imageType = vk::ImageType::e2D,
                            .format = format,
                            .extent = extent,
                            .mipLevels = mipLevels,
                            .arrayLayers = 1,
                            .samples = vk::SampleCountFlagBits::e1,
                            .tiling = vk::ImageTiling::eOptimal,
                            .usage = usage },
                          allocationInfo };

    constexpr auto dstLayout{ vk::ImageLayout::eTransferDstOptimal };
    constexpr auto srcLayout{ vk::ImageLayout::eTransferSrcOptimal };
    constexpr auto sampledLayout{ vk::ImageLayout::eShaderReadOnlyOptimal };
    const auto upload{ beginUpload() };
    constexpr auto transferStages{ vk::PipelineStageFlagBits2::eCopy | vk::PipelineStageFlagBits2::eBlit };
    transitionImage(upload, { .dstStageMask = transferStages,
                              .dstAccessMask = vk::AccessFlagBits2::eTransferWrite,
                              .oldLayout = vk::ImageLayout::eUndefined,
                              .newLayout = dstLayout,
                              .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                              .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                              .image = textureImage.get(),
                              .subresourceRange = colorRange });
    const auto mipLayers{ [](std::uint32_t level)
                          {
                              return vk::ImageSubresourceLayers{ .aspectMask = vk::ImageAspectFlagBits::eColor,
                                                                 .mipLevel = level,
                                                                 .layerCount = 1 };
                          } };
    upload.copyBufferToImage(staging.get(), textureImage.get(), dstLayout,
                             vk::BufferImageCopy{ .imageSubresource = mipLayers(0), .imageExtent = extent });

    vk::Offset3D mipEnd{ imageWidth, imageHeight, 1 };
    for (std::uint32_t level{ 1 }; level < mipLevels; ++level)
    {
        auto sourceRange{ colorRange };
        sourceRange.baseMipLevel = level - 1;
        sourceRange.levelCount = 1;
        transitionImage(upload, { .srcStageMask = transferStages,
                                  .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
                                  .dstStageMask = vk::PipelineStageFlagBits2::eBlit,
                                  .dstAccessMask = vk::AccessFlagBits2::eTransferRead,
                                  .oldLayout = dstLayout,
                                  .newLayout = srcLayout,
                                  .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                                  .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                                  .image = textureImage.get(),
                                  .subresourceRange = sourceRange });
        const vk::Offset3D nextEnd{ std::max(mipEnd.x / 2, 1), std::max(mipEnd.y / 2, 1), 1 };
        const vk::ImageBlit blit{
            .srcSubresource = mipLayers(level - 1),
            .srcOffsets = std::array{ vk::Offset3D{}, mipEnd },
            .dstSubresource = mipLayers(level),
            .dstOffsets = std::array{ vk::Offset3D{}, nextEnd }
        };
        upload.blitImage(textureImage.get(), srcLayout, textureImage.get(), dstLayout, blit, vk::Filter::eLinear);
        mipEnd = nextEnd;
    }

    const auto makeSampled{ [&](vk::ImageLayout oldLayout, std::uint32_t firstMip, std::uint32_t count)
                            {
                                auto range{ colorRange };
                                range.baseMipLevel = firstMip;
                                range.levelCount = count;
                                transitionImage(upload, { .srcStageMask = transferStages,
                                                          .srcAccessMask = vk::AccessFlagBits2::eTransferRead | vk::AccessFlagBits2::eTransferWrite,
                                                          .dstStageMask = vk::PipelineStageFlagBits2::eFragmentShader,
                                                          .dstAccessMask = vk::AccessFlagBits2::eShaderSampledRead,
                                                          .oldLayout = oldLayout,
                                                          .newLayout = sampledLayout,
                                                          .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                                                          .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                                                          .image = textureImage.get(),
                                                          .subresourceRange = range });
                            } };
    if (mipLevels > 1)
    {
        makeSampled(srcLayout, 0, mipLevels - 1);
    }
    makeSampled(dstLayout, mipLevels - 1, 1);
    finishUpload(upload);
    staging = {};

    textureView = device.createImageView({ .image = textureImage.get(), .viewType = vk::ImageViewType::e2D, .format = format, .subresourceRange = colorRange });
    const auto filter{ (features & linearFilter) ? vk::Filter::eLinear : vk::Filter::eNearest };
    textureSampler = device.createSampler({ .magFilter = filter,
                                            .minFilter = filter,
                                            .mipmapMode = mipLevels > 1 ? vk::SamplerMipmapMode::eLinear
                                                                        : vk::SamplerMipmapMode::eNearest,
                                            .addressModeU = vk::SamplerAddressMode::eRepeat,
                                            .addressModeV = vk::SamplerAddressMode::eRepeat,
                                            .maxLod = static_cast<float>(mipLevels - 1) });

    constexpr vk::DescriptorPoolSize poolSize{
        .type = vk::DescriptorType::eCombinedImageSampler, .descriptorCount = 1
    };
    textureDescriptorPool = device.createDescriptorPool({ .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                                                          .maxSets = 1,
                                                          .poolSizeCount = 1,
                                                          .pPoolSizes = &poolSize });
    auto sets{ device.allocateDescriptorSets({ .descriptorPool = *textureDescriptorPool, .descriptorSetCount = 1, .pSetLayouts = &*textureDescriptorLayout }) };
    textureDescriptor = std::move(sets.front());
    const vk::DescriptorImageInfo imageInfo{
        .sampler = *textureSampler, .imageView = *textureView, .imageLayout = sampledLayout
    };
    device.updateDescriptorSets(vk::WriteDescriptorSet{
                                    .dstSet = *textureDescriptor,
                                    .dstBinding = 0,
                                    .descriptorCount = 1,
                                    .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                                    .pImageInfo = &imageInfo },
                                {});
}

void Rasterizer::createFrameResources()
{
    const vk::CommandPoolCreateInfo poolInfo{
        .flags = vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
        .queueFamilyIndex = graphicsQueueFamily
    };
    commandPool = device.createCommandPool(poolInfo);

    const vk::CommandBufferAllocateInfo allocateInfo{
        .commandPool = *commandPool,
        .level = vk::CommandBufferLevel::ePrimary,
        .commandBufferCount = maxFramesInFlight
    };
    auto buffers{ device.allocateCommandBuffers(allocateInfo) };
    for (std::size_t i{}; i < frames.size(); ++i)
    {
        frames[i].commandBuffer = std::move(buffers[i]);
        frames[i].imageAvailable = device.createSemaphore(vk::SemaphoreCreateInfo{});
        frames[i].fence = device.createFence(vk::FenceCreateInfo{ .flags = vk::FenceCreateFlagBits::eSignaled });
    }
    createPresentSemaphores();
}

void Rasterizer::createCameraDescriptors()
{
    constexpr vk::DescriptorPoolSize poolSize{
        .type = vk::DescriptorType::eUniformBuffer, .descriptorCount = maxFramesInFlight
    };
    cameraDescriptorPool = device.createDescriptorPool({ .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                                                         .maxSets = maxFramesInFlight,
                                                         .poolSizeCount = 1,
                                                         .pPoolSizes = &poolSize });
    std::array<vk::DescriptorSetLayout, maxFramesInFlight> layouts{};
    layouts.fill(*cameraDescriptorLayout);
    auto sets{ device.allocateDescriptorSets({ .descriptorPool = *cameraDescriptorPool, .descriptorSetCount = maxFramesInFlight, .pSetLayouts = layouts.data() }) };

    for (std::size_t i{}; i < frames.size(); ++i)
    {
        auto& frame{ frames[i] };
        frame.cameraUniform = createBuffer(sizeof(glm::mat4), vk::BufferUsageFlagBits::eUniformBuffer, mappedUpload);
        frame.cameraDescriptor = std::move(sets[i]);
        const vk::DescriptorBufferInfo bufferInfo{ .buffer = frame.cameraUniform.get(), .range = sizeof(glm::mat4) };
        const vk::WriteDescriptorSet write{
            .dstSet = *frame.cameraDescriptor,
            .dstBinding = 0,
            .descriptorCount = 1,
            .descriptorType = vk::DescriptorType::eUniformBuffer,
            .pBufferInfo = &bufferInfo
        };
        device.updateDescriptorSets(write, {});
    }
}

void Rasterizer::frameScene(const glm::vec3& lower, const glm::vec3& upper)
{
    const glm::dvec3 halfSize{ (glm::dvec3(upper) - glm::dvec3(lower)) * 0.5 };
    const auto radius{ glm::length(halfSize) };
    const double aspect{ static_cast<double>(swapchainExtent.width) / swapchainExtent.height };
    const auto halfFov{ glm::radians(static_cast<double>(verticalFovDegrees)) * 0.5 };
    const auto limitingHalfFov{ std::min(halfFov, std::atan(std::tan(halfFov) * aspect)) };
    // fit the entire bounding sphere in both dimensions of the initial viewport
    const auto distance{ 1.1 * radius / std::sin(limitingHalfFov) };
    const glm::dvec3 eye{ glm::dvec3(lower) + halfSize + glm::dvec3{ 0.0, 0.0, distance } };
    cameraPosition = glm::vec3{ eye };
    cameraSceneSize = static_cast<float>(radius);
    cameraFarPlane = static_cast<float>(std::max(100.0 * radius, distance + 2.0 * radius));
    if (0.1f * cameraSceneSize <= 0.0f || !std::isfinite(cameraFarPlane) ||
        !std::isfinite(cameraPosition.z))
    {
        throw std::runtime_error("glTF scene bounds cannot be framed");
    }
    cameraYaw = 0.0f;
    cameraPitch = 0.0f;
}

void Rasterizer::updateCameraUniform(const Buffer& uniform) const
{
    static_assert(sizeof(glm::mat4) == 16 * sizeof(float));
    const glm::vec3 lookDirection{
        std::sin(cameraYaw) * std::cos(cameraPitch),
        std::sin(cameraPitch),
        -std::cos(cameraYaw) * std::cos(cameraPitch)
    };
    const auto view{ glm::lookAtRH(glm::vec3{ 0.0f }, lookDirection, { 0.0f, 1.0f, 0.0f }) *
                     glm::translate(glm::mat4{ 1.0f }, -cameraPosition) };
    const auto aspect{ static_cast<float>(swapchainExtent.width) / static_cast<float>(swapchainExtent.height) };
    auto projection{ glm::perspectiveRH_ZO(glm::radians(verticalFovDegrees), aspect,
                                           0.1f * cameraSceneSize, cameraFarPlane) };
    projection[1][1] *= -1.0f; // Vulkan's framebuffer Y points down.
    const auto viewProjection{ projection * view };

    // The frame fence has signaled, so the GPU is no longer reading this buffer.
    std::memcpy(uniform.mappedData(), &viewProjection[0][0], sizeof(viewProjection));
    uniform.flush();
}

void Rasterizer::createPresentSemaphores()
{
    // waiting on image acquisition ensures presentation has consumed that image's previous signal
    renderFinished.reserve(swapchainImages.size());
    for (std::size_t i{}; i < swapchainImages.size(); ++i)
    {
        renderFinished.emplace_back(device.createSemaphore(vk::SemaphoreCreateInfo{}));
    }
}

bool Rasterizer::drawFrame()
{
    if (window.consumeFramebufferResize())
    {
        recreateSwapchain();
        return false;
    }

    constexpr auto timeout{ std::numeric_limits<std::uint64_t>::max() };
    const auto& frame{ frames[currentFrame] };
    if (device.waitForFences(*frame.fence, vk::True, timeout) != vk::Result::eSuccess)
    {
        throw std::runtime_error("failed to wait for the previous frame");
    }

    const auto [acquireResult, imageIndex]{ swapchain.acquireNextImage(timeout, *frame.imageAvailable) };
    if (acquireResult == vk::Result::eErrorOutOfDateKHR)
    {
        recreateSwapchain();
        return false;
    }
    if (acquireResult != vk::Result::eSuccess && acquireResult != vk::Result::eSuboptimalKHR)
    {
        throw std::runtime_error("failed to acquire a swapchain image: " + vk::to_string(acquireResult));
    }

    updateCameraUniform(frame.cameraUniform);
    frame.commandBuffer.reset();
    recordCommandBuffer(frame, imageIndex);
    device.resetFences(*frame.fence);

    const vk::SemaphoreSubmitInfo waitInfo{
        .semaphore = *frame.imageAvailable,
        .stageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput
    };
    const vk::SemaphoreSubmitInfo signalInfo{
        .semaphore = *renderFinished[imageIndex],
        .stageMask = vk::PipelineStageFlagBits2::eAllCommands
    };
    const vk::CommandBufferSubmitInfo bufferInfo{ .commandBuffer = *frame.commandBuffer };
    const vk::SubmitInfo2 submitInfo{
        .waitSemaphoreInfoCount = 1,
        .pWaitSemaphoreInfos = &waitInfo,
        .commandBufferInfoCount = 1,
        .pCommandBufferInfos = &bufferInfo,
        .signalSemaphoreInfoCount = 1,
        .pSignalSemaphoreInfos = &signalInfo
    };
    graphicsQueue.submit2(submitInfo, *frame.fence);

    const vk::PresentInfoKHR presentInfo{
        .waitSemaphoreCount = 1,
        .pWaitSemaphores = &*renderFinished[imageIndex],
        .swapchainCount = 1,
        .pSwapchains = &*swapchain,
        .pImageIndices = &imageIndex
    };
    const auto presentResult{ graphicsQueue.presentKHR(presentInfo) };
    if (presentResult == vk::Result::eErrorOutOfDateKHR || presentResult == vk::Result::eSuboptimalKHR ||
        acquireResult == vk::Result::eSuboptimalKHR)
    {
        recreateSwapchain();
    }
    currentFrame = (currentFrame + 1) % maxFramesInFlight;
    return presentResult == vk::Result::eSuccess || presentResult == vk::Result::eSuboptimalKHR;
}

void Rasterizer::recordCommandBuffer(const FrameResources& frame, std::uint32_t imageIndex) const
{
    const auto& commandBuffer{ frame.commandBuffer };
    commandBuffer.begin(vk::CommandBufferBeginInfo{ .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit });

    const auto image{ swapchainImages[imageIndex] };
    constexpr vk::ImageSubresourceRange colorRange{
        .aspectMask = vk::ImageAspectFlagBits::eColor,
        .levelCount = 1,
        .layerCount = 1
    };

    // frame clears the whole image so its previous contents can be discarded
    transitionImage(commandBuffer, vk::ImageMemoryBarrier2{
                                       .srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                                       .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                                       .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                                       .oldLayout = vk::ImageLayout::eUndefined,
                                       .newLayout = vk::ImageLayout::eColorAttachmentOptimal,
                                       .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                                       .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                                       .image = image,
                                       .subresourceRange = colorRange });

    constexpr auto depthLayout{ vk::ImageLayout::eDepthStencilAttachmentOptimal };
    transitionImage(commandBuffer, vk::ImageMemoryBarrier2{
                                       .dstStageMask = vk::PipelineStageFlagBits2::eEarlyFragmentTests | vk::PipelineStageFlagBits2::eLateFragmentTests,
                                       .dstAccessMask = vk::AccessFlagBits2::eDepthStencilAttachmentRead | vk::AccessFlagBits2::eDepthStencilAttachmentWrite,
                                       .oldLayout = vk::ImageLayout::eUndefined,
                                       .newLayout = depthLayout,
                                       .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                                       .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                                       .image = frame.depth->image.get(),
                                       .subresourceRange = { .aspectMask = vk::ImageAspectFlagBits::eDepth, .levelCount = 1, .layerCount = 1 } });
    const vk::RenderingAttachmentInfo depthAttachment{
        .imageView = *frame.depth->view,
        .imageLayout = depthLayout,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eDontCare,
        .clearValue = vk::ClearValue{ vk::ClearDepthStencilValue{ .depth = 1.0f } }
    };
    const vk::RenderingAttachmentInfo colorAttachment{
        .imageView = *swapchainImageViews[imageIndex],
        .imageLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .loadOp = vk::AttachmentLoadOp::eClear,
        .storeOp = vk::AttachmentStoreOp::eStore,
        .clearValue = vk::ClearValue{ vk::ClearColorValue{ std::array{ 0.0f, 0.0f, 0.0f, 1.0f } } }
    };
    const vk::Rect2D renderArea{ .extent = swapchainExtent };
    const vk::RenderingInfo renderingInfo{
        .renderArea = renderArea,
        .layerCount = 1,
        .colorAttachmentCount = 1,
        .pColorAttachments = &colorAttachment,
        .pDepthAttachment = &depthAttachment
    };
    commandBuffer.beginRendering(renderingInfo);
    const bool wireframe{ renderMode == RenderMode::Wireframe };
    commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, wireframe ? *wireframePipeline : *graphicsPipeline);
    const vk::Viewport viewport{
        .width = static_cast<float>(swapchainExtent.width),
        .height = static_cast<float>(swapchainExtent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f
    };
    commandBuffer.setViewport(0, viewport);
    commandBuffer.setScissor(0, renderArea);

    constexpr vk::DeviceSize vertexOffset{};
    commandBuffer.bindVertexBuffers(0, vertexBuffer.get(), vertexOffset);
    commandBuffer.bindIndexBuffer(indexBuffer.get(), 0, vk::IndexType::eUint32);
    commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *pipelineLayout, 0, *frame.cameraDescriptor, {});
    if (!wireframe)
    {
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *pipelineLayout, 1, *textureDescriptor, {});
    }
    for (const auto& draw : draws)
    {
        const auto& range{ draw.range };
        const auto frontFace{ wireframe ? std::nullopt : draw.frontFace };
        commandBuffer.setCullMode(frontFace ? vk::CullModeFlagBits::eBack : vk::CullModeFlagBits::eNone);
        commandBuffer.setFrontFace(frontFace.value_or(vk::FrontFace::eCounterClockwise));
        commandBuffer.pushConstants(*pipelineLayout, vk::ShaderStageFlagBits::eVertex, 0,
                                    sizeof(range.world), &range.world);
        commandBuffer.drawIndexed(wireframe ? range.wireIndexCount : range.indexCount, 1,
                                  wireframe ? range.firstWireIndex : range.firstIndex, 0, 0);
    }
    commandBuffer.endRendering();

    transitionImage(commandBuffer, vk::ImageMemoryBarrier2{
                                       .srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
                                       .srcAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
                                       .oldLayout = vk::ImageLayout::eColorAttachmentOptimal,
                                       .newLayout = vk::ImageLayout::ePresentSrcKHR,
                                       .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
                                       .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
                                       .image = image,
                                       .subresourceRange = colorRange });
    commandBuffer.end();
}

void Rasterizer::transitionImage(const vk::raii::CommandBuffer& commandBuffer, const vk::ImageMemoryBarrier2& barrier)
{
    const vk::DependencyInfo dependencyInfo{
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier
    };
    commandBuffer.pipelineBarrier2(dependencyInfo);
}
