#include "scene.hpp"

void DrawRange::offsetWireframeIndices(std::uint32_t triangleIndexCount)
{
    firstWireIndex += triangleIndexCount;
}
