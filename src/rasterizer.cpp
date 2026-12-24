#include "rasterizer.hpp"

#include <GLFW/glfw3.h>
#include <vulkan/vulkan_raii.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <print>
#include <stdexcept>
#include <string>
#include <vector>

Rasterizer::Rasterizer()
{
    initVulkan();
    std::print("hello rasterizer\n");
}

void Rasterizer::run()
{
    while (window.shouldClose() == false)
    {
        Window::pollEvents();
    }
}

void Rasterizer::initVulkan()
{
    createInstance();
    setupDebugMessenger();
    createSurface();
    pickPhysicalDevice();
    createLogicalDevice();
    createSwapchain();
    createImageViews();
    createGraphicsPipeline();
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
    bool supportsRequiredFeatures{ features.template get<vk::PhysicalDeviceVulkan11Features>().shaderDrawParameters &&
                                   features.template get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering };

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

    // create structure chain for features
    vk::StructureChain<vk::PhysicalDeviceFeatures2,
                       vk::PhysicalDeviceVulkan11Features,
                       vk::PhysicalDeviceVulkan13Features,
                       vk::PhysicalDeviceExtendedDynamicStateFeaturesEXT>
        featureChain{
            {},                               // vk::PhysicalDeviceFeatures2 (empty for now)
            { .shaderDrawParameters = true }, // enable shader draw parameters from vulkan 1.1
            { .dynamicRendering = true },     // enable dynamic rendering from vulkan 1.3
            { .extendedDynamicState = true }  // enable extended dynamic state
        };

    // assign priority to influence the scheduling of command buffer execution
    float queuePriority{ 0.5f };

    // specify the number of queues we want for a single queue family
    vk::DeviceQueueCreateInfo deviceQueueCreateInfo{
        .queueFamilyIndex = *queueIndex,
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
    graphicsQueue = vk::raii::Queue(device, *queueIndex, 0);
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
    const auto presentMode{ std::ranges::find(presentModes, vk::PresentModeKHR::eMailbox) != presentModes.end()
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
        .clipped = vk::True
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

void Rasterizer::createGraphicsPipeline()
{
    const auto shaderModule{ createShaderModule(RASTERIZER_SHADER_PATH) };
    const std::array shaderStages{
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eVertex, .module = *shaderModule, .pName = "vertMain" },
        vk::PipelineShaderStageCreateInfo{
            .stage = vk::ShaderStageFlagBits::eFragment, .module = *shaderModule, .pName = "fragMain" }
    };

    // The vertex shader supplies the triangle's positions and colors.
    constexpr vk::PipelineVertexInputStateCreateInfo vertexInput{};
    constexpr vk::PipelineInputAssemblyStateCreateInfo inputAssembly{
        .topology = vk::PrimitiveTopology::eTriangleList,
        .primitiveRestartEnable = vk::False
    };

    constexpr std::array dynamicStates{ vk::DynamicState::eViewport, vk::DynamicState::eScissor };
    const vk::PipelineDynamicStateCreateInfo dynamicState{
        .dynamicStateCount = static_cast<std::uint32_t>(dynamicStates.size()),
        .pDynamicStates = dynamicStates.data()
    };
    constexpr vk::PipelineViewportStateCreateInfo viewportState{ .viewportCount = 1, .scissorCount = 1 };

    constexpr vk::PipelineRasterizationStateCreateInfo rasterization{
        .depthClampEnable = vk::False,
        .rasterizerDiscardEnable = vk::False,
        .polygonMode = vk::PolygonMode::eFill,
        .cullMode = vk::CullModeFlagBits::eBack,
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

    pipelineLayout = device.createPipelineLayout(vk::PipelineLayoutCreateInfo{});

    const vk::StructureChain<vk::GraphicsPipelineCreateInfo, vk::PipelineRenderingCreateInfo> pipelineInfo{
        { .stageCount = static_cast<std::uint32_t>(shaderStages.size()),
          .pStages = shaderStages.data(),
          .pVertexInputState = &vertexInput,
          .pInputAssemblyState = &inputAssembly,
          .pViewportState = &viewportState,
          .pRasterizationState = &rasterization,
          .pMultisampleState = &multisampling,
          .pColorBlendState = &colorBlending,
          .pDynamicState = &dynamicState,
          .layout = *pipelineLayout,
          .renderPass = nullptr },
        { .colorAttachmentCount = 1, .pColorAttachmentFormats = &swapchainImageFormat }
    };

    graphicsPipeline = device.createGraphicsPipeline(nullptr, pipelineInfo.get<vk::GraphicsPipelineCreateInfo>());
}
