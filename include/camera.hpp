#pragma once

#include <glm/mat4x4.hpp>
#include <glm/vec3.hpp>

class Window;

class Camera
{
  public:
    void update(const Window& window, float deltaSeconds);
    void frameBounds(const glm::vec3& lower, const glm::vec3& upper);
    [[nodiscard]] glm::mat4 viewProjection(float aspect) const;
    [[nodiscard]] glm::vec3 worldPosition() const;

  private:
    static constexpr float cameraSize{ 1.0f };
    static constexpr float verticalFovDegrees{ 60.0f };

    glm::vec3 position{ 0.0f };
    float farPlane{ 100.0f * cameraSize };
    float speedScale{ 1.0f };
    float yaw{};
    float pitch{};
};
