#define VMA_IMPLEMENTATION
#define VMA_DYNAMIC_VULKAN_FUNCTIONS 0
#include "gpu_memory.hpp"

#include <stdexcept>
#include <string>
#include <utility>

static void checkVma(VkResult result, const char* operation)
{
    if (result != VK_SUCCESS)
    {
        throw std::runtime_error(std::string(operation) + ": " + vk::to_string(static_cast<vk::Result>(result)));
    }
}

Allocator createAllocator(vk::Instance instance, vk::PhysicalDevice physicalDevice, vk::Device device)
{
    VmaAllocatorCreateInfo info{};
    info.physicalDevice = physicalDevice;
    info.device = device;
    info.instance = instance;
    info.vulkanApiVersion = VK_API_VERSION_1_3;
    VmaAllocator allocator{};
    checkVma(vmaCreateAllocator(&info, &allocator), "vmaCreateAllocator");
    return { allocator, vmaDestroyAllocator };
}

Buffer::Buffer(VmaAllocator allocator, const vk::BufferCreateInfo& info, const VmaAllocationCreateInfo& allocationInfo)
    : allocator{ allocator }
{
    VmaAllocationInfo details{};
    checkVma(vmaCreateBuffer(allocator, &static_cast<const VkBufferCreateInfo&>(info), &allocationInfo,
                             &buffer, &allocation, &details),
             "vmaCreateBuffer");
    mapped = details.pMappedData;
}

Buffer::~Buffer()
{
    reset();
}

Buffer::Buffer(Buffer&& other) noexcept
{
    *this = std::move(other);
}

Buffer& Buffer::operator=(Buffer&& other) noexcept
{
    if (this != &other)
    {
        reset();
        allocator = std::exchange(other.allocator, nullptr);
        buffer = std::exchange(other.buffer, VK_NULL_HANDLE);
        allocation = std::exchange(other.allocation, nullptr);
        mapped = std::exchange(other.mapped, nullptr);
    }
    return *this;
}

vk::Buffer Buffer::get() const
{
    return buffer;
}

void* Buffer::mappedData() const
{
    return mapped;
}

void Buffer::flush() const
{
    checkVma(vmaFlushAllocation(allocator, allocation, 0, VK_WHOLE_SIZE), "vmaFlushAllocation");
}

void Buffer::reset() noexcept
{
    if (allocation != nullptr)
    {
        vmaDestroyBuffer(allocator, buffer, allocation);
    }
}

Image::Image(VmaAllocator allocator, const vk::ImageCreateInfo& info, const VmaAllocationCreateInfo& allocationInfo)
    : allocator{ allocator }
{
    checkVma(vmaCreateImage(allocator, &static_cast<const VkImageCreateInfo&>(info), &allocationInfo,
                            &image, &allocation, nullptr),
             "vmaCreateImage");
}

Image::~Image()
{
    reset();
}

Image::Image(Image&& other) noexcept
{
    *this = std::move(other);
}

Image& Image::operator=(Image&& other) noexcept
{
    if (this != &other)
    {
        reset();
        allocator = std::exchange(other.allocator, nullptr);
        image = std::exchange(other.image, VK_NULL_HANDLE);
        allocation = std::exchange(other.allocation, nullptr);
    }
    return *this;
}

vk::Image Image::get() const
{
    return image;
}

void Image::reset() noexcept
{
    if (allocation != nullptr)
    {
        vmaDestroyImage(allocator, image, allocation);
    }
}
