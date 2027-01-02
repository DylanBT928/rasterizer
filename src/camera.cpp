#include "camera.hpp"

#include "window.hpp"

#include <GLFW/glfw3.h>
#include <glm/common.hpp>
#include <glm/ext/matrix_clip_space.hpp>
#include <glm/ext/matrix_transform.hpp>
#include <glm/geometric.hpp>
#include <glm/trigonometric.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

void Camera::update(const Window& window, float deltaSeconds)
{
    constexpr float movementSpeed{ 2.0f * cameraSize };
    constexpr float turnSpeed{ glm::radians(90.0f) };
    constexpr float pitchLimit{ glm::radians(89.0f) };

    const auto speedDirection{ static_cast<int>(window.isKeyDown(GLFW_KEY_EQUAL) || window.isKeyDown(GLFW_KEY_KP_ADD)) -
                               static_cast<int>(window.isKeyDown(GLFW_KEY_MINUS) || window.isKeyDown(GLFW_KEY_KP_SUBTRACT)) };
    speedScale = std::clamp(speedScale * std::exp(static_cast<float>(speedDirection) * deltaSeconds * 1.5f),
                            0.25f, 3.0f);

    const auto axis{ [&window](int positive, int negative)
                     {
                         return static_cast<float>(window.isKeyDown(positive)) -
                                static_cast<float>(window.isKeyDown(negative));
                     } };
    yaw += axis(GLFW_KEY_RIGHT, GLFW_KEY_LEFT) * turnSpeed * deltaSeconds;
    pitch = std::clamp(pitch + axis(GLFW_KEY_UP, GLFW_KEY_DOWN) * turnSpeed * deltaSeconds, -pitchLimit, pitchLimit);

    const glm::vec3 forward{ std::sin(yaw), 0.0f, -std::cos(yaw) };
    const glm::vec3 right{ std::cos(yaw), 0.0f, std::sin(yaw) };
    const glm::vec3 up{ 0.0f, 1.0f, 0.0f };
    const auto movement{ axis(GLFW_KEY_W, GLFW_KEY_S) * forward +
                         axis(GLFW_KEY_D, GLFW_KEY_A) * right +
                         axis(GLFW_KEY_SPACE, GLFW_KEY_LEFT_CONTROL) * up };
    if (glm::dot(movement, movement) > 0.0f)
    {
        const float sprintMultiplier{ window.isKeyDown(GLFW_KEY_LEFT_SHIFT) ? 2.0f : 1.0f };
        position += glm::normalize(movement) * movementSpeed * speedScale * sprintMultiplier * deltaSeconds;
    }
}

void Camera::frameBounds(const glm::vec3& lower, const glm::vec3& upper)
{
    const glm::dvec3 halfSize{ (glm::dvec3(upper) - glm::dvec3(lower)) * 0.5 };
    const auto radius{ glm::length(halfSize) };
    const auto farthestCorner{ glm::max(glm::abs(glm::dvec3(lower)), glm::abs(glm::dvec3(upper))) };
    farPlane = static_cast<float>(std::max(100.0 * cameraSize, 2.0 * glm::length(farthestCorner)));

    if (radius <= 0.0 || !std::isfinite(farPlane))
    {
        throw std::runtime_error("glTF scene bounds cannot be framed");
    }
}

glm::mat4 Camera::viewProjection(float aspect) const
{
    const glm::vec3 lookDirection{ std::sin(yaw) * std::cos(pitch),
                                   std::sin(pitch),
                                   -std::cos(yaw) * std::cos(pitch) };
    const auto view{ glm::lookAtRH(glm::vec3{ 0.0f }, lookDirection, { 0.0f, 1.0f, 0.0f }) *
                     glm::translate(glm::mat4{ 1.0f }, -position) };

    auto projection{ glm::perspectiveRH_ZO(glm::radians(verticalFovDegrees), aspect,
                                           0.1f * cameraSize, farPlane) };
    projection[1][1] *= -1.0f; // vulkan's framebuffer Y points down

    return projection * view;
}

glm::vec3 Camera::worldPosition() const
{
    return position;
}
