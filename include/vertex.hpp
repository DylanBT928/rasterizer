#pragma once

#include <glm/vec2.hpp>
#include <glm/vec3.hpp>

#include <cstdint>

struct Vertex
{
    glm::vec3 position;
    glm::vec3 color;
    glm::vec2 uv;
    std::uint32_t textured;
};
