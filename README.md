<div align="center">

# rasterizer 📐

### Vulkan Rasterizer in C++23

<p align="center">

<img src="assets/progress/08%29%20cornell%20box.png" width="47%" alt="cornell box" />
<img src="assets/progress/13%29%20bistro%20with%20occlusion.png" width="52%" alt="bistro" />

</p>

</div>


## Build and Run

```sh
nix develop
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
./build/rasterizer/rasterizer <asset> # .obj / .gltf / .glb
```

Debug builds require `VK_LAYER_KHRONOS_validation` and print Vulkan warnings and errors to stderr. Otherwise, configure with `-DCMAKE_BUILD_TYPE=Release`.


## Keybinds

| Key | Action |
| --- | --- |
| `WASD` | Movement |
| Arrow keys | Look around |
| `Space` | Fly up |
| `Ctrl` | Fly down |
| `Shift` | Move camera 2x faster |
| `+` / `-` | Increase / decrease camera movement speed |
| `F11` | Toggle borderless fullscreen |
| `M` | Toggle between solid and wireframe view |
| `U` | Toggle framerate cap (capped at 60 FPS) |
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

4. bunny

![bunny](assets/progress/04%29%20bunny.png)

5. bunny wireframe

![bunny wireframe](assets/progress/05%29%20bunny%20wireframe.png)

6. bunny flat shading

![bunny flat shading](assets/progress/06%29%20bunny%20flat%20shading.png)

7. kitty cube

![kitty cube](assets/progress/07%29%20kitty%20cube.png)

8. cornell box

![cornell box](assets/progress/08%29%20cornell%20box.png)

9. bistro wireframe

![bistro wireframe](assets/progress/09%29%20bistro%20wireframe.png)

10. bistro

![bistro](assets/progress/10%29%20bistro.png)

11. bistro with textures

![bistro with textures](assets/progress/11%29%20bistro%20with%20textures.png)

12. bistro with incorrect occlusion

![bistro with incorrect occlusion](assets/progress/12%29%20bistro%20with%20incorrect%20occlusion.png)

13. bistro with occlusion

![bistro with occlusion](assets/progress/13%29%20bistro%20with%20occlusion.png)

</details>


## License

This project is licensed under the Apache License 2.0. See the [LICENSE](LICENSE) file for details.
