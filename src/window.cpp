#include "window.hpp"

#include <GLFW/glfw3.h>

#include <stdexcept>

Window::Window(int width, int height, const char* title)
{
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_FALSE);

    handle = glfwCreateWindow(width, height, title, nullptr, nullptr);
    if (handle == nullptr)
    {
        throw std::runtime_error("failed to create glfw window");
    }

    glfwSetKeyCallback(handle, [](GLFWwindow* window, int key, int, int action, int)
                       {
                           if (key == GLFW_KEY_Q && action == GLFW_PRESS)
                           {
                               glfwSetWindowShouldClose(window, GLFW_TRUE);
                           }
                       });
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

void Window::pollEvents()
{
    glfwPollEvents();
}
