{
  description = "software rasterizer flake";

  inputs = {
    nixpkgs.url = "https://channels.nixos.org/nixpkgs-unstable/nixexprs.tar.zst";
  };

  outputs =
    { self, nixpkgs }:
    let
      system = "x86_64-linux";
      pkgs = import nixpkgs { inherit system; };
      imgui = pkgs.imgui.override {
        IMGUI_BUILD_VULKAN_BINDING = true;
        IMGUI_BUILD_OPENGL3_BINDING = false;
      };
    in
    {
      devShells.${system}.default = pkgs.mkShell {
        packages = with pkgs; [
          cmake
          ninja
          vulkan-tools
          vulkan-headers
          vulkan-loader
          vulkan-memory-allocator
          vulkan-validation-layers
          glfw
          imgui
          glm
          tinyobjloader
          tinygltf_2
          shader-slang
          stb
        ];

        VK_LAYER_PATH = "${pkgs.vulkan-validation-layers}/share/vulkan/explicit_layer.d";

        shellHook = ''
          export CMAKE_INCLUDE_PATH="${pkgs.stb}/include/stb''${CMAKE_INCLUDE_PATH:+:$CMAKE_INCLUDE_PATH}"
          export CPLUS_INCLUDE_PATH="${pkgs.stb}/include/stb''${CPLUS_INCLUDE_PATH:+:$CPLUS_INCLUDE_PATH}"
          export C_INCLUDE_PATH="${pkgs.stb}/include/stb''${C_INCLUDE_PATH:+:$C_INCLUDE_PATH}"
        '';
      };
    };
}
