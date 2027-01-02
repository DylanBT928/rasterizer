#include "rasterizer.hpp"

#include <GLFW/glfw3.h>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_vulkan.h>
#include <stb_image.h>

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <format>
#include <fstream>
#include <limits>
#include <map>
#include <optional>
#include <print>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

struct DrawPushConstants
{
    glm::mat4 world;
    glm::vec4 baseColorFactor;
    glm::vec4 uvTransform;
    float alphaCutoff;
    std::uint32_t alphaMode;
    std::uint32_t hasTexture;
};

static_assert(offsetof(DrawPushConstants, baseColorFactor) == 64);
static_assert(offsetof(DrawPushConstants, uvTransform) == 80);
static_assert(offsetof(DrawPushConstants, alphaCutoff) == 96);
static_assert(sizeof(DrawPushConstants) <= 128);

Rasterizer::Rasterizer(const char* assetPath)
{
    initVulkan(assetPath);
}

Rasterizer::~Rasterizer()
{
    if (imguiInitialized)
    {
        device.waitIdle();
        ImGui_ImplVulkan_Shutdown();
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
    }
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
                const auto now{ std::chrono::steady_clock::now() };
                const auto sampleSeconds{ std::chrono::duration<double>(now - fpsSampleStart).count() };
                if (sampleSeconds >= 1.0)
                {
                    fps = static_cast<float>(static_cast<double>(framesPresented) / sampleSeconds);
                    fpsSampleStart = now;
                    framesPresented = 0;
                }
                if (window.consumeRenderModeToggle())
                {
                    renderMode = renderMode == RenderMode::Default ? RenderMode::Wireframe : RenderMode::Default;
                }
                if (window.consumeFramerateToggle())
                {
                    framerateUnlocked = !framerateUnlocked;
                    recreateSwapchain();
                }
                const auto elapsed{ std::chrono::duration<float>(now - previousTime).count() };
                previousTime = now;
                camera.update(window, std::min(elapsed, 0.05f));
                renderImGui();
                if (drawFrame())
                {
                    ++framesPresented;
                }

                if (!framerateUnlocked)
                {
                    std::this_thread::sleep_until(frameStart + frameInterval);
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
    auto mesh{ loadMesh(assetPath) };
    createMeshBuffers(mesh);
    createTextures(mesh.textures);
    createCameraDescriptors();
    initImGui();
}

void Rasterizer::createInstance()
{
    constexpr vk::ApplicationInfo appInfo{
        .pApplicationName = "rasterizer",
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
    while (device.waitForFences(*uploadFence, vk::True, timeout) == vk::Result::eTimeout)
    {
    }
}

void Rasterizer::createMeshBuffers(MeshData& mesh)
{
    if (mesh.bounds)
    {
        camera.frameBounds(mesh.bounds->lower, mesh.bounds->upper);
    }
    drawOrderInfo = analyzeDrawOrder(mesh);
    draws = std::move(mesh.draws);
    materials = std::move(mesh.materials);

    const auto vertexBytes{ mesh.vertices.size() * sizeof(Vertex) };
    const auto triangleBytes{ mesh.indices.size() * sizeof(std::uint32_t) };
    const auto wireframeBytes{ mesh.wireframeIndices.size() * sizeof(std::uint32_t) };
    const auto indexBytes{ triangleBytes + wireframeBytes };

    const auto staging{ createBuffer(vertexBytes + indexBytes, vk::BufferUsageFlagBits::eTransferSrc, mappedUpload) };
    auto* data{ static_cast<std::byte*>(staging.mappedData()) };
    std::memcpy(data, mesh.vertices.data(), vertexBytes);
    std::memcpy(data + vertexBytes, mesh.indices.data(), triangleBytes);
    std::memcpy(data + vertexBytes + triangleBytes, mesh.wireframeIndices.data(), wireframeBytes);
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
    constexpr vk::PushConstantRange drawConstants{
        .stageFlags = vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
        .size = sizeof(DrawPushConstants)
    };
    pipelineLayout = device.createPipelineLayout({ .setLayoutCount = static_cast<std::uint32_t>(layouts.size()),
                                                   .pSetLayouts = layouts.data(),
                                                   .pushConstantRangeCount = 1,
                                                   .pPushConstantRanges = &drawConstants });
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
            .location = 1, .binding = 0, .format = vk::Format::eR32G32B32A32Sfloat, .offset = offsetof(Vertex, color) },
        vk::VertexInputAttributeDescription{
            .location = 2, .binding = 0, .format = vk::Format::eR32G32Sfloat, .offset = offsetof(Vertex, uv) }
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
    vk::PipelineColorBlendAttachmentState colorAttachment{
        .blendEnable = vk::False,
        .colorWriteMask = vk::ColorComponentFlagBits::eR | vk::ColorComponentFlagBits::eG |
                          vk::ColorComponentFlagBits::eB | vk::ColorComponentFlagBits::eA
    };
    const vk::PipelineColorBlendStateCreateInfo colorBlending{
        .logicOpEnable = vk::False,
        .attachmentCount = 1,
        .pAttachments = &colorAttachment
    };
    vk::PipelineDepthStencilStateCreateInfo depthState{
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

    colorAttachment.blendEnable = vk::True;
    colorAttachment.srcColorBlendFactor = vk::BlendFactor::eSrcAlpha;
    colorAttachment.dstColorBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
    colorAttachment.srcAlphaBlendFactor = vk::BlendFactor::eOne;
    colorAttachment.dstAlphaBlendFactor = vk::BlendFactor::eOneMinusSrcAlpha;
    depthState.depthWriteEnable = vk::False;
    blendPipeline = device.createGraphicsPipeline(nullptr, pipelineInfo.get<vk::GraphicsPipelineCreateInfo>());

    shaderStages[0].pName = "wireframeVertMain";
    shaderStages[1].pName = "wireframeFragMain";
    colorAttachment.blendEnable = vk::False;
    depthState.depthWriteEnable = vk::True;
    vertexInput.vertexAttributeDescriptionCount = 1; // the wireframe shader only needs positions
    inputAssembly.topology = vk::PrimitiveTopology::eLineList;
    wireframePipeline = device.createGraphicsPipeline(nullptr, pipelineInfo.get<vk::GraphicsPipelineCreateInfo>());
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
    if (imguiInitialized)
    {
        ImGui_ImplVulkan_Shutdown();
        initImGuiVulkan();
    }
}

void Rasterizer::initImGuiVulkan()
{
    imguiColorFormat = static_cast<VkFormat>(swapchainImageFormat);

    ImGui_ImplVulkan_InitInfo info{};
    info.ApiVersion = VK_API_VERSION_1_4;
    info.Instance = *instance;
    info.PhysicalDevice = *physicalDevice;
    info.Device = *device;
    info.QueueFamily = graphicsQueueFamily;
    info.Queue = *graphicsQueue;
    info.DescriptorPoolSize = 16;
    info.MinImageCount = 2;
    info.ImageCount = static_cast<std::uint32_t>(swapchainImages.size());
    info.UseDynamicRendering = true;
    info.PipelineInfoMain.MSAASamples = VK_SAMPLE_COUNT_1_BIT;

    auto& rendering{ info.PipelineInfoMain.PipelineRenderingCreateInfo };
    rendering.sType = VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO;
    rendering.colorAttachmentCount = 1;
    rendering.pColorAttachmentFormats = &imguiColorFormat;
    rendering.depthAttachmentFormat = static_cast<VkFormat>(depthFormat);

    if (!ImGui_ImplVulkan_Init(&info))
    {
        throw std::runtime_error("failed to initialize ImGui Vulkan backend");
    }
}

void Rasterizer::initImGui()
{
    IMGUI_CHECKVERSION();

    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;

    if (!ImGui_ImplGlfw_InitForVulkan(window.nativeHandle(), false))
    {
        ImGui::DestroyContext();
        throw std::runtime_error("failed to initialize ImGui GLFW backend");
    }

    try
    {
        initImGuiVulkan();
    }
    catch (...)
    {
        ImGui_ImplGlfw_Shutdown();
        ImGui::DestroyContext();
        throw;
    }

    imguiInitialized = true;
}

void Rasterizer::renderImGui()
{
    ImGui_ImplVulkan_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({ 10.0f, 10.0f }, ImGuiCond_Always);
    constexpr auto overlayFlags{ ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                 ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav };

    ImGui::Begin("fps", nullptr, overlayFlags);

    // show fps
    ImGui::Text("%.1f fps", fps);

    ImGui::NewLine();

    // show camera world position
    const auto position{ camera.worldPosition() };
    ImGui::Text("x: %.2f", position.x);
    ImGui::Text("y: %.2f", position.y);
    ImGui::Text("z: %.2f", position.z);
    ImGui::End();

    ImGui::Render();
}

void Rasterizer::createTextures(std::vector<TextureData>& sources)
{
    const auto count{ static_cast<std::uint32_t>(sources.size() + 1) };
    const vk::DescriptorPoolSize poolSize{ .type = vk::DescriptorType::eCombinedImageSampler, .descriptorCount = count };
    textureDescriptorPool = device.createDescriptorPool({ .flags = vk::DescriptorPoolCreateFlagBits::eFreeDescriptorSet,
                                                          .maxSets = count,
                                                          .poolSizeCount = 1,
                                                          .pPoolSizes = &poolSize });
    textures.reserve(count);
    TextureData white{ .width = 1, .height = 1, .pixels = { 255, 255, 255, 255 } };
    textures.push_back(uploadTexture(white));
    for (auto& source : sources)
    {
        textures.push_back(uploadTexture(source));
        source = {};
    }
}

Rasterizer::SampledTexture Rasterizer::uploadTexture(const TextureData& source)
{
    const auto maxDimension{ physicalDevice.getProperties().limits.maxImageDimension2D };
    if (source.width == 0 || source.height == 0 || source.width > maxDimension || source.height > maxDimension ||
        source.pixels.size() != static_cast<std::size_t>(source.width) * source.height * 4)
    {
        throw std::runtime_error("invalid or unsupported base-color texture dimensions");
    }
    const auto byteCount{ source.pixels.size() };
    auto staging{ createBuffer(byteCount, vk::BufferUsageFlagBits::eTransferSrc, mappedUpload) };
    std::memcpy(staging.mappedData(), source.pixels.data(), byteCount);
    staging.flush();

    constexpr auto format{ vk::Format::eR8G8B8A8Srgb };
    const vk::Extent3D extent{ source.width, source.height, 1 };
    const auto features{ physicalDevice.getFormatProperties(format).optimalTilingFeatures };
    constexpr auto linearFilter{ vk::FormatFeatureFlagBits::eSampledImageFilterLinear };
    constexpr auto blitFeatures{ vk::FormatFeatureFlagBits::eBlitSrc | vk::FormatFeatureFlagBits::eBlitDst | linearFilter };
    const auto mipLevels{ source.mipmapped && (features & blitFeatures) == blitFeatures
                              ? std::bit_width(std::max(extent.width, extent.height))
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
    SampledTexture texture{};
    texture.image = Image{ allocator.get(),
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
                              .image = texture.image.get(),
                              .subresourceRange = colorRange });
    const auto mipLayers{ [](std::uint32_t level)
                          {
                              return vk::ImageSubresourceLayers{ .aspectMask = vk::ImageAspectFlagBits::eColor,
                                                                 .mipLevel = level,
                                                                 .layerCount = 1 };
                          } };
    upload.copyBufferToImage(staging.get(), texture.image.get(), dstLayout,
                             vk::BufferImageCopy{ .imageSubresource = mipLayers(0), .imageExtent = extent });

    vk::Offset3D mipEnd{ static_cast<std::int32_t>(source.width), static_cast<std::int32_t>(source.height), 1 };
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
                                  .image = texture.image.get(),
                                  .subresourceRange = sourceRange });
        const vk::Offset3D nextEnd{ std::max(mipEnd.x / 2, 1), std::max(mipEnd.y / 2, 1), 1 };
        const vk::ImageBlit blit{
            .srcSubresource = mipLayers(level - 1),
            .srcOffsets = std::array{ vk::Offset3D{}, mipEnd },
            .dstSubresource = mipLayers(level),
            .dstOffsets = std::array{ vk::Offset3D{}, nextEnd }
        };
        upload.blitImage(texture.image.get(), srcLayout, texture.image.get(), dstLayout, blit, vk::Filter::eLinear);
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
                                                          .image = texture.image.get(),
                                                          .subresourceRange = range });
                            } };
    if (mipLevels > 1)
    {
        makeSampled(srcLayout, 0, mipLevels - 1);
    }
    makeSampled(dstLayout, mipLevels - 1, 1);
    finishUpload(upload);
    staging = {};

    texture.view = device.createImageView({ .image = texture.image.get(), .viewType = vk::ImageViewType::e2D, .format = format, .subresourceRange = colorRange });
    const auto filter{ [&](TextureFilter requested)
                       {
                           return requested == TextureFilter::Linear && (features & linearFilter)
                                      ? vk::Filter::eLinear
                                      : vk::Filter::eNearest;
                       } };
    const auto addressMode{ [](TextureWrap wrap)
                            {
                                switch (wrap)
                                {
                                case TextureWrap::MirroredRepeat:
                                    return vk::SamplerAddressMode::eMirroredRepeat;
                                case TextureWrap::ClampToEdge:
                                    return vk::SamplerAddressMode::eClampToEdge;
                                default:
                                    return vk::SamplerAddressMode::eRepeat;
                                }
                            } };
    texture.sampler = device.createSampler({ .magFilter = filter(source.magFilter),
                                             .minFilter = filter(source.minFilter),
                                             .mipmapMode = source.mipFilter == TextureFilter::Linear
                                                               ? vk::SamplerMipmapMode::eLinear
                                                               : vk::SamplerMipmapMode::eNearest,
                                             .addressModeU = addressMode(source.wrapU),
                                             .addressModeV = addressMode(source.wrapV),
                                             .maxLod = static_cast<float>(mipLevels - 1) });

    auto sets{ device.allocateDescriptorSets({ .descriptorPool = *textureDescriptorPool, .descriptorSetCount = 1, .pSetLayouts = &*textureDescriptorLayout }) };
    texture.descriptor = std::move(sets.front());
    const vk::DescriptorImageInfo imageInfo{
        .sampler = *texture.sampler, .imageView = *texture.view, .imageLayout = sampledLayout
    };
    device.updateDescriptorSets(vk::WriteDescriptorSet{
                                    .dstSet = *texture.descriptor,
                                    .dstBinding = 0,
                                    .descriptorCount = 1,
                                    .descriptorType = vk::DescriptorType::eCombinedImageSampler,
                                    .pImageInfo = &imageInfo },
                                {});
    return texture;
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

void Rasterizer::updateCameraUniform(const Buffer& uniform) const
{
    static_assert(sizeof(glm::mat4) == 16 * sizeof(float));
    const auto aspect{ static_cast<float>(swapchainExtent.width) / static_cast<float>(swapchainExtent.height) };
    const auto viewProjection{ camera.viewProjection(aspect) };

    // frame fence has signaled so the gpu is no longer reading this buffer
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
    if (wireframe)
    {
        commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *wireframePipeline);
        for (const auto& draw : draws)
        {
            recordDraw(commandBuffer, draw, true);
        }
    }
    else
    {
        commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *graphicsPipeline);
        for (std::size_t i{}; i < draws.size(); ++i)
        {
            if (!drawOrderInfo[i].blended)
            {
                recordDraw(commandBuffer, draws[i], false);
            }
        }
        const auto aspect{ static_cast<float>(swapchainExtent.width) / static_cast<float>(swapchainExtent.height) };
        const auto blended{ sortBlendedDraws(draws, drawOrderInfo, camera.viewProjection(aspect)) };
        if (!blended.empty())
        {
            commandBuffer.bindPipeline(vk::PipelineBindPoint::eGraphics, *blendPipeline);
            for (const auto index : blended)
            {
                recordDraw(commandBuffer, draws[index], false);
            }
        }
    }
    ImGui_ImplVulkan_RenderDrawData(ImGui::GetDrawData(), *commandBuffer);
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

void Rasterizer::recordDraw(const vk::raii::CommandBuffer& commandBuffer, const MeshDraw& draw, bool wireframe) const
{
    const auto& range{ draw.range };
    const auto frontFace{ wireframe ? std::nullopt : draw.frontFace };
    commandBuffer.setCullMode(frontFace ? vk::CullModeFlagBits::eBack : vk::CullModeFlagBits::eNone);
    commandBuffer.setFrontFace(frontFace == FaceWinding::Clockwise ? vk::FrontFace::eClockwise
                                                                   : vk::FrontFace::eCounterClockwise);
    const auto& material{ materials[draw.materialIndex] };
    const bool hasTexture{ material.baseColorTexture >= 0 && draw.hasTexcoords };
    const auto slot{ hasTexture ? static_cast<std::size_t>(material.baseColorTexture) + 1 : 0 };
    if (!wireframe)
    {
        commandBuffer.bindDescriptorSets(vk::PipelineBindPoint::eGraphics, *pipelineLayout, 1,
                                         *textures[slot].descriptor, {});
    }
    const DrawPushConstants constants{ .world = range.world,
                                       .baseColorFactor = material.baseColorFactor,
                                       .uvTransform = material.uvTransform,
                                       .alphaCutoff = material.alphaCutoff,
                                       .alphaMode = static_cast<std::uint32_t>(material.alphaMode),
                                       .hasTexture = static_cast<std::uint32_t>(hasTexture) };
    commandBuffer.pushConstants(*pipelineLayout, vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment,
                                0, sizeof(constants), &constants);
    commandBuffer.drawIndexed(wireframe ? range.wireIndexCount : range.indexCount, 1,
                              wireframe ? range.firstWireIndex : range.firstIndex, 0, 0);
}

void Rasterizer::transitionImage(const vk::raii::CommandBuffer& commandBuffer, const vk::ImageMemoryBarrier2& barrier)
{
    const vk::DependencyInfo dependencyInfo{
        .imageMemoryBarrierCount = 1,
        .pImageMemoryBarriers = &barrier
    };
    commandBuffer.pipelineBarrier2(dependencyInfo);
}
