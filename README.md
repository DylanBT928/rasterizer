# software rasterizer 📐

A software rasterizer using Vulkan-Hpp RAII, C++23, and GLFW.


## Build and Run

```sh
nix develop
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/rasterizer/rasterizer <obj_files>
```

Debug builds require `VK_LAYER_KHRONOS_validation` and print Vulkan warnings and errors to stderr. Otherwise, configure with `-DCMAKE_BUILD_TYPE=Release`.

## Keybinds

| Key | Action |
| --- | --- |
| `WASD` | Movement |
| Arrow keys | Look around |
| `Space` | Fly up |
| `Ctrl` | Fly down |
| `F11` | Toggle borderless fullscreen |
| `M` | Toggle between solid and wireframe view |
| `Q` | Quit |


## Progress

<details>
<summary>Screenshots</summary>

1. triangle:

![triangle](assets/progress/01%29%20triangle.png)

2. square

![square](assets/progress/02%29%20square.png)

3. cube

![cube](assets/progress/03%29%20cube.png)

</details>


## License

This project is licensed under the Apache License 2.0. See the [LICENSE](LICENSE) file for details.
