#include "rasterizer.hpp"

#include <GLFW/glfw3.h>
#include <vulkan/vulkan_raii.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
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
    while (!window.shouldClose())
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

    if (glfwCreateWindowSurface(*instance, window.nativeHandle(), nullptr, &createdSurface) != 0)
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

    // look for a queue that supports graphics commands
    auto queueFamilies{ pd.getQueueFamilyProperties() };
    bool supportsGraphics{ std::ranges::any_of(queueFamilies, [](const auto& qfp)
                                               { return !!(qfp.queueFlags & vk::QueueFlagBits::eGraphics); }) };

    // each required device extension must be supported
    std::vector<const char*> requiredDeviceExtensions{ vk::KHRSwapchainExtensionName };
    auto availableDeviceExtensions{ pd.enumerateDeviceExtensionProperties() };
    auto supportsExtension{
        [&availableDeviceExtensions](const auto& requiredName)
        {
            return std::ranges::any_of(availableDeviceExtensions, [requiredName](const auto& extension)
                                       { return std::strcmp(extension.extensionName, requiredName) == 0; });
        }
    };
    bool supportsRequiredExtensions{ std::ranges::all_of(requiredDeviceExtensions, supportsExtension) };

    // each optionally supported required features must be supported
    auto features{ pd.template getFeatures2<vk::PhysicalDeviceFeatures2,
                                            vk::PhysicalDeviceVulkan11Features,
                                            vk::PhysicalDeviceVulkan13Features>() };
    bool supportsRequiredFeatures{ features.template get<vk::PhysicalDeviceVulkan11Features>().shaderDrawParameters &&
                                   features.template get<vk::PhysicalDeviceVulkan13Features>().dynamicRendering };

    return supportsVulkan1_3 && supportsGraphics && supportsRequiredExtensions && supportsRequiredFeatures;
}

void Rasterizer::createLogicalDevice()
{
    std::vector<vk::QueueFamilyProperties> queueFamilyProperties{ physicalDevice.getQueueFamilyProperties() };

    // query for both graphics and presentation support
    std::uint32_t queueIndex{ ~0u };
    for (std::uint32_t qfpIndex{}; qfpIndex < queueFamilyProperties.size(); ++qfpIndex)
    {
        if ((queueFamilyProperties[qfpIndex].queueFlags & vk::QueueFlagBits::eGraphics) &&
            physicalDevice.getSurfaceSupportKHR(qfpIndex, *surface))
        {
            queueIndex = qfpIndex;
            break;
        }
    }

    if (queueIndex == ~0u)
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
        .queueFamilyIndex = queueIndex,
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
    graphicsQueue = vk::raii::Queue(device, queueIndex, 0);
}
