#include "mesh.hpp"

#include "gltf_loader.hpp"
#include "obj_loader.hpp"

#include <filesystem>
#include <limits>
#include <stdexcept>
#include <utility>

MeshData loadMesh(const char* path)
{
    MeshData mesh{};

    const auto extension{ std::filesystem::path(path).extension() };
    if (extension == ".obj")
    {
        auto model{ appendObj(path, mesh.vertices, mesh.indices, mesh.wireframeIndices) };
        mesh.draws = std::move(model.draws);
        mesh.materials = std::move(model.materials);
        mesh.textures = std::move(model.textures);
    }
    else
    {
        auto scene{ appendGltf(path, extension == ".glb", mesh.vertices, mesh.indices, mesh.wireframeIndices) };
        mesh.draws = std::move(scene.draws);
        mesh.materials = std::move(scene.materials);
        mesh.textures = std::move(scene.textures);
        mesh.bounds = SceneBounds{ scene.lower, scene.upper };
    }

    if (mesh.wireframeIndices.size() > std::numeric_limits<std::uint32_t>::max() - mesh.indices.size())
    {
        throw std::runtime_error("mesh exceeds the combined triangle and wireframe index limit");
    }

    // wireframe indices follow the triangle indices in the same buffer
    for (auto& draw : mesh.draws)
    {
        draw.range.offsetWireframeIndices(static_cast<std::uint32_t>(mesh.indices.size()));
    }

    return mesh;
}
