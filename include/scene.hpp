#pragma once

#include <glm/mat4x4.hpp>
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

struct DrawRange
{
    std::uint32_t firstIndex{};
    std::uint32_t indexCount{};
    std::uint32_t firstWireIndex{};
    std::uint32_t wireIndexCount{};
    glm::mat4 world{ 1.0f };

    void offsetWireframeIndices(std::uint32_t triangleIndexCount);
};

struct SceneBounds
{
    glm::vec3 lower;
    glm::vec3 upper;
};

enum class FaceWinding
{
    Clockwise,
    CounterClockwise
};
