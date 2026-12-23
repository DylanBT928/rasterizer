#pragma once

struct GlfwGuard
{
    GlfwGuard();
    ~GlfwGuard();

    GlfwGuard(const GlfwGuard&) = delete;
    GlfwGuard(GlfwGuard&&) = delete;

    GlfwGuard& operator=(const GlfwGuard&) = delete;
    GlfwGuard& operator=(GlfwGuard&&) = delete;
};
