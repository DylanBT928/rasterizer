#include "window.hpp"

#include <GLFW/glfw3.h>

#include <stdexcept>
#include <utility>

Window::Window(int width, int height, const char* title)
{
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
#ifdef GLFW_WAYLAND_APP_ID
    glfwWindowHintString(GLFW_WAYLAND_APP_ID, "rasterizer");
#endif

    handle = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (handle == nullptr)
    {
        throw std::runtime_error("failed to create glfw window");
    }

    glfwSetWindowUserPointer(handle, this);
    glfwSetFramebufferSizeCallback(handle, [](GLFWwindow* window, int, int)
                                   { static_cast<Window*>(glfwGetWindowUserPointer(window))->framebufferResized = true; });
    glfwSetKeyCallback(handle, [](GLFWwindow* window, int key, int, int action, int)
                       {
                           if (action != GLFW_PRESS)
                           {
                               return;
                           }
                           if (key == GLFW_KEY_Q)
                           {
                               glfwSetWindowShouldClose(window, GLFW_TRUE);
                           }
                           else if (key == GLFW_KEY_F11)
                           {
                               auto* self{ static_cast<Window*>(glfwGetWindowUserPointer(window)) };
                               self->fullscreenToggleRequested = self->fullscreenToggleRequested == false;
                           }
                           else if (key == GLFW_KEY_M)
                           {
                               auto* self{ static_cast<Window*>(glfwGetWindowUserPointer(window)) };
                               self->renderModeToggleRequested = self->renderModeToggleRequested == false;
                           }
                           else if (key == GLFW_KEY_U)
                           {
                               auto* self{ static_cast<Window*>(glfwGetWindowUserPointer(window)) };
                               self->framerateToggleRequested = self->framerateToggleRequested == false;
                           } });
}

Window::~Window()
{
    glfwDestroyWindow(handle);
}

bool Window::shouldClose() const
{
    return glfwWindowShouldClose(handle) != GLFW_FALSE;
}

bool Window::isKeyDown(int key) const
{
    return glfwGetKey(handle, key) == GLFW_PRESS;
}

GLFWwindow* Window::nativeHandle() const
{
    return handle;
}

bool Window::consumeFramebufferResize()
{
    return std::exchange(framebufferResized, false);
}

bool Window::consumeRenderModeToggle()
{
    return std::exchange(renderModeToggleRequested, false);
}

bool Window::consumeFramerateToggle()
{
    return std::exchange(framerateToggleRequested, false);
}

void Window::pollEvents()
{
    glfwPollEvents();
    if (std::exchange(fullscreenToggleRequested, false) && shouldClose() == false)
    {
        toggleFullscreen();
    }
}

void Window::toggleFullscreen()
{
    if (glfwGetWindowMonitor(handle) != nullptr)
    {
        glfwSetWindowMonitor(handle, nullptr, windowedX, windowedY, windowedWidth, windowedHeight, GLFW_DONT_CARE);
        return;
    }

    glfwGetWindowSize(handle, &windowedWidth, &windowedHeight);
    auto* monitor{ glfwGetPrimaryMonitor() };
#ifdef GLFW_WAYLAND_APP_ID
    // wayland does not expose window's global position
    if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
#endif
    {
        glfwGetWindowPos(handle, &windowedX, &windowedY);
        const int centerX{ windowedX + windowedWidth / 2 };
        const int centerY{ windowedY + windowedHeight / 2 };
        int monitorCount{};
        auto* monitors{ glfwGetMonitors(&monitorCount) };
        for (int i{}; i < monitorCount; ++i)
        {
            int x{}, y{}, width{}, height{};
            glfwGetMonitorWorkarea(monitors[i], &x, &y, &width, &height);
            if (centerX >= x && centerX < x + width && centerY >= y && centerY < y + height)
            {
                monitor = monitors[i];
                break;
            }
        }
    }

    if (monitor != nullptr)
    {
        const auto* mode{ glfwGetVideoMode(monitor) };
        if (mode != nullptr)
        {
            glfwSetWindowMonitor(handle, monitor, 0, 0, mode->width, mode->height, mode->refreshRate);
        }
    }
}
