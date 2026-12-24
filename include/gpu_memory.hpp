#pragma once

#include <vk_mem_alloc.h>
#include <vulkan/vulkan.hpp>

#include <memory>
#include <type_traits>

using Allocator = std::unique_ptr<std::remove_pointer_t<VmaAllocator>, decltype(&vmaDestroyAllocator)>;

Allocator createAllocator(vk::Instance instance, vk::PhysicalDevice physicalDevice, vk::Device device);

// allocator must outlive its buffers and images
class Buffer
{
  public:
    Buffer() = default;
    Buffer(VmaAllocator allocator, const vk::BufferCreateInfo& info, const VmaAllocationCreateInfo& allocationInfo);
    ~Buffer();

    Buffer(const Buffer&) = delete;
    Buffer& operator=(const Buffer&) = delete;
    Buffer(Buffer&& other) noexcept;
    Buffer& operator=(Buffer&& other) noexcept;

    vk::Buffer get() const;
    void* mappedData() const;
    void flush() const;

  private:
    void reset() noexcept;

    VmaAllocator allocator{};
    VkBuffer buffer{};
    VmaAllocation allocation{};
    void* mapped{};
};

class Image
{
  public:
    Image() = default;
    Image(VmaAllocator allocator, const vk::ImageCreateInfo& info, const VmaAllocationCreateInfo& allocationInfo);
    ~Image();

    Image(const Image&) = delete;
    Image& operator=(const Image&) = delete;
    Image(Image&& other) noexcept;
    Image& operator=(Image&& other) noexcept;

    vk::Image get() const;

  private:
    void reset() noexcept;

    VmaAllocator allocator{};
    VkImage image{};
    VmaAllocation allocation{};
};
