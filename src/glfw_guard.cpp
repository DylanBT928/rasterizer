#include "glfw_guard.hpp"

#include <GLFW/glfw3.h>

#include <stdexcept>

GlfwGuard::GlfwGuard()
{
    if (glfwInit() == GLFW_FALSE)
    {
        throw std::runtime_error("failed to initialize glfw");
    }
}

GlfwGuard::~GlfwGuard()
{
    glfwTerminate();
}
