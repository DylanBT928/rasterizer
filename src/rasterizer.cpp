#include "rasterizer.hpp"

#include <GLFW/glfw3.h>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>
#include <vulkan/vulkan_raii.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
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
#include <utility>
#include <vector>

Rasterizer::Rasterizer()
{
    cameraYaw = std::atan2(-cameraPosition.x, cameraPosition.z);
    cameraPitch = std::atan2(-cameraPosition.y, std::hypot(cameraPosition.x, cameraPosition.z));
    initVulkan();
}

void Rasterizer::run()
{
    auto previousTime{ std::chrono::steady_clock::now() };
    auto fpsSampleStart{ previousTime };
    std::uint64_t framesPresented{};
    try
    {
        while (window.shouldClose() == false)
        {
            window.pollEvents();
            if (window.shouldClose() == false)
            {
                const auto now{ std::chrono::steady_clock::now() };
                const auto elapsed{ std::chrono::duration<float>(now - previousTime).count() };
                previousTime = now;
                updateCamera(std::min(elapsed, 0.05f));
                if (drawFrame())
                {
                    ++framesPresented;
                }

                const auto sampleEnd{ std::chrono::steady_clock::now() };
                const auto sampleSeconds{ std::chrono::duration<double>(sampleEnd - fpsSampleStart).count() };
                if (sampleSeconds >= 1.0)
                {
                    std::println("fps: {:.1f}", static_cast<double>(framesPresented) / sampleSeconds);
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
    constexpr float movementSpeed{ 2.0f };
    constexpr float turnSpeed{ glm::radians(90.0f) };
    constexpr float pitchLimit{ glm::radians(89.0f) };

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
        cameraPosition += glm::normalize(movement) * movementSpeed * deltaSeconds;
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
    window.consumeFramebufferResize();
    createPipelineLayout();
    createGraphicsPipeline();
    createFrameResources();
    createCubeBuffers();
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

    createSwapchain();
    createImageViews();
    window.consumeFramebufferResize();
    createPresentSemaphores();
    if (swapchainImageFormat != oldFormat)
    {
        graphicsPipeline.clear();
        createGraphicsPipeline();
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
    cameraDescriptorLayout = device.createDescriptorSetLayout({
        .bindingCount = 1,
        .pBindings = &cameraBinding
    });
    pipelineLayout = device.createPipelineLayout({
        .setLayoutCount = 1,
        .pSetLayouts = &*cameraDescriptorLayout
    });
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

    constexpr vk::VertexInputBindingDescription vertexBinding{
        .binding = 0, .stride = sizeof(Vertex), .inputRate = vk::VertexInputRate::eVertex
    };
    constexpr std::array vertexAttributes{
        vk::VertexInputAttributeDescription{
            .location = 0, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(Vertex, position)
        },
        vk::VertexInputAttributeDescription{
            .location = 1, .binding = 0, .format = vk::Format::eR32G32B32Sfloat, .offset = offsetof(Vertex, color)
        }
    };
    const vk::PipelineVertexInputStateCreateInfo vertexInput{
        .vertexBindingDescriptionCount = 1,
        .pVertexBindingDescriptions = &vertexBinding,
        .vertexAttributeDescriptionCount = static_cast<std::uint32_t>(vertexAttributes.size()),
        .pVertexAttributeDescriptions = vertexAttributes.data()
    };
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

Rasterizer::AllocatedBuffer Rasterizer::createBuffer(vk::DeviceSize size, vk::BufferUsageFlags usage,
                                                     vk::MemoryPropertyFlags properties) const
{
    AllocatedBuffer allocation{};
    allocation.buffer = device.createBuffer({ .size = size, .usage = usage, .sharingMode = vk::SharingMode::eExclusive });
    const auto requirements{ allocation.buffer.getMemoryRequirements() };
    const auto memoryProperties{ physicalDevice.getMemoryProperties() };
    for (std::uint32_t i{}; i < memoryProperties.memoryTypeCount; ++i)
    {
        if ((requirements.memoryTypeBits & (1u << i)) != 0 &&
            (memoryProperties.memoryTypes[i].propertyFlags & properties) == properties)
        {
            allocation.memory = device.allocateMemory({ .allocationSize = requirements.size, .memoryTypeIndex = i });
            allocation.buffer.bindMemory(*allocation.memory, 0);
            return allocation;
        }
    }
    throw std::runtime_error("failed to find compatible buffer memory");
}

void Rasterizer::createCubeBuffers()
{
    constexpr std::array<Vertex, 8> vertices{{
        { { -0.5f,  0.5f,  0.5f }, { 1.0f, 0.0f, 0.0f } },
        { {  0.5f,  0.5f,  0.5f }, { 0.0f, 1.0f, 0.0f } },
        { {  0.5f, -0.5f,  0.5f }, { 0.0f, 0.0f, 1.0f } },
        { { -0.5f, -0.5f,  0.5f }, { 1.0f, 1.0f, 1.0f } },
        { { -0.5f,  0.5f, -0.5f }, { 0.0f, 1.0f, 1.0f } },
        { {  0.5f,  0.5f, -0.5f }, { 1.0f, 0.0f, 1.0f } },
        { {  0.5f, -0.5f, -0.5f }, { 1.0f, 1.0f, 0.0f } },
        { { -0.5f, -0.5f, -0.5f }, { 0.0f, 0.0f, 0.0f } }
    }};
    constexpr std::array<std::uint16_t, 36> indices{
        0, 1, 2, 0, 2, 3, // front
        1, 5, 6, 1, 6, 2, // right
        5, 4, 7, 5, 7, 6, // back
        4, 0, 3, 4, 3, 7, // left
        4, 5, 1, 4, 1, 0, // top
        3, 2, 6, 3, 6, 7  // bottom
    };
    constexpr auto vertexBytes{ vertices.size() * sizeof(Vertex) };
    constexpr auto indexBytes{ indices.size() * sizeof(indices[0]) };
    cubeIndexCount = static_cast<std::uint32_t>(indices.size());

    const auto staging{ createBuffer(vertexBytes + indexBytes, vk::BufferUsageFlagBits::eTransferSrc,
                                    vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent) };
    auto* data{ static_cast<std::byte*>(staging.memory.mapMemory(0, vertexBytes + indexBytes)) };
    std::memcpy(data, vertices.data(), vertexBytes);
    std::memcpy(data + vertexBytes, indices.data(), indexBytes);
    staging.memory.unmapMemory();

    vertexBuffer = createBuffer(vertexBytes, vk::BufferUsageFlagBits::eTransferDst | vk::BufferUsageFlagBits::eVertexBuffer,
                                vk::MemoryPropertyFlagBits::eDeviceLocal);
    indexBuffer = createBuffer(indexBytes, vk::BufferUsageFlagBits::eTransferDst | vk::BufferUsageFlagBits::eIndexBuffer,
                               vk::MemoryPropertyFlagBits::eDeviceLocal);

    const auto commands{ device.allocateCommandBuffers({
        .commandPool = *commandPool, .level = vk::CommandBufferLevel::ePrimary, .commandBufferCount = 1
    }) };
    const auto& upload{ commands.front() };
    upload.begin({ .flags = vk::CommandBufferUsageFlagBits::eOneTimeSubmit });
    upload.copyBuffer(*staging.buffer, *vertexBuffer.buffer, vk::BufferCopy{ .size = vertexBytes });
    upload.copyBuffer(*staging.buffer, *indexBuffer.buffer, vk::BufferCopy{ .srcOffset = vertexBytes, .size = indexBytes });

    constexpr vk::MemoryBarrier2 inputBarrier{
        .srcStageMask = vk::PipelineStageFlagBits2::eCopy,
        .srcAccessMask = vk::AccessFlagBits2::eTransferWrite,
        .dstStageMask = vk::PipelineStageFlagBits2::eVertexInput,
        .dstAccessMask = vk::AccessFlagBits2::eVertexAttributeRead | vk::AccessFlagBits2::eIndexRead
    };
    upload.pipelineBarrier2({ .memoryBarrierCount = 1, .pMemoryBarriers = &inputBarrier });
    upload.end();

    const vk::CommandBufferSubmitInfo commandInfo{ .commandBuffer = *upload };
    graphicsQueue.submit2(vk::SubmitInfo2{ .commandBufferInfoCount = 1, .pCommandBufferInfos = &commandInfo });
    graphicsQueue.waitIdle(); // The staging buffer is only needed during this upload.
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
    cameraDescriptorPool = device.createDescriptorPool({
        .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
        .maxSets = maxFramesInFlight,
        .poolSizeCount = 1,
        .pPoolSizes = &poolSize
    });
    std::array<vk::DescriptorSetLayout, maxFramesInFlight> layouts{};
    layouts.fill(*cameraDescriptorLayout);
    auto sets{ device.allocateDescriptorSets({
        .descriptorPool = *cameraDescriptorPool, .descriptorSetCount = maxFramesInFlight, .pSetLayouts = layouts.data()
    }) };

    for (std::size_t i{}; i < frames.size(); ++i)
    {
        auto& frame{ frames[i] };
        frame.cameraUniform = createBuffer(sizeof(glm::mat4), vk::BufferUsageFlagBits::eUniformBuffer,
                                          vk::MemoryPropertyFlagBits::eHostVisible | vk::MemoryPropertyFlagBits::eHostCoherent);
        frame.cameraDescriptor = std::move(sets[i]);
        const vk::DescriptorBufferInfo bufferInfo{ .buffer = *frame.cameraUniform.buffer, .range = sizeof(glm::mat4) };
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

void Rasterizer::updateCameraUniform(const AllocatedBuffer& uniform) const
{
    static_assert(sizeof(glm::mat4) == 16 * sizeof(float));
    const glm::vec3 lookDirection{
        std::sin(cameraYaw) * std::cos(cameraPitch),
        std::sin(cameraPitch),
        -std::cos(cameraYaw) * std::cos(cameraPitch)
    };
    const auto view{ glm::lookAtRH(cameraPosition, cameraPosition + lookDirection, { 0.0f, 1.0f, 0.0f }) };
    const auto aspect{ static_cast<float>(swapchainExtent.width) / static_cast<float>(swapchainExtent.height) };
    auto projection{ glm::perspectiveRH_ZO(glm::radians(60.0f), aspect, 0.1f, 100.0f) };
    projection[1][1] *= -1.0f; // Vulkan's framebuffer Y points down.
    const auto viewProjection{ projection * view };

    // The frame fence has signaled, so the GPU is no longer reading this buffer.
    auto* data{ uniform.memory.mapMemory(0, sizeof(viewProjection)) };
    std::memcpy(data, &viewProjection[0][0], sizeof(viewProjection));
    uniform.memory.unmapMemory();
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
    transitionSwapchainImage(commandBuffer, vk::ImageMemoryBarrier2{
        .srcStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .dstStageMask = vk::PipelineStageFlagBits2::eColorAttachmentOutput,
        .dstAccessMask = vk::AccessFlagBits2::eColorAttachmentWrite,
        .oldLayout = vk::ImageLayout::eUndefined,
        .newLayout = vk::ImageLayout::eColorAttachmentOptimal,
        .srcQueueFamilyIndex = vk::QueueFamilyIgnored,
        .dstQueueFamilyIndex = vk::QueueFamilyIgnored,
        .image = image,
        .subresourceRange = colorRange });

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
        .pColorAttachments = &colorAttachment
    };
    commandBuffer.beginRendering(renderingInfo);
    commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *graphicsPipeline);
    const vk::Viewport viewport{
        .width = static_cast<float>(swapchainExtent.width),
        .height = static_cast<float>(swapchainExtent.height),
        .minDepth = 0.0f,
        .maxDepth = 1.0f
    };
    commandBuffer.setViewport(0, viewport);
    commandBuffer.setScissor(0, renderArea);

    constexpr vk::DeviceSize vertexOffset{};
    commandBuffer.bindVertexBuffers(0, *vertexBuffer.buffer, vertexOffset);
    commandBuffer.bindIndexBuffer(*indexBuffer.buffer, 0, vk::IndexType::eUint16);
    commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *pipelineLayout, 0, *frame.cameraDescriptor, {});
    commandBuffer.drawIndexed(cubeIndexCount, 1, 0, 0, 0);
    commandBuffer.endRendering();

    transitionSwapchainImage(commandBuffer, vk::ImageMemoryBarrier2{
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

void Rasterizer::transitionSwapchainImage(const vk::raii::CommandBuffer& commandBuffer,
                                         const vk::ImageMemoryBarrier2& barrier)
{
    const vk::DependencyInfo dependencyInfo{
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier
    };
    commandBuffer.pipelineBarrier2(dependencyInfo);
}
