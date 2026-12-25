#pragma once

struct GLFWwindow;

class Window
{
  public:
    Window(int width, int height, const char* title);
    ~Window();

    Window(const Window&) = delete;
    Window(Window&&) = delete;

    Window& operator=(const Window&) = delete;
    Window& operator=(Window&&) = delete;

    [[nodiscard]] bool shouldClose() const;
    [[nodiscard]] bool isKeyDown(int key) const;
    [[nodiscard]] GLFWwindow* nativeHandle() const;
    bool consumeFramebufferResize();
    bool consumeRenderModeToggle();
    bool consumeFramerateToggle();
    void pollEvents();

  private:
    void toggleFullscreen();

    GLFWwindow* handle{ nullptr };
    bool framebufferResized{};
    bool fullscreenToggleRequested{};
    bool renderModeToggleRequested{};
    bool framerateToggleRequested{};
    int windowedX{};
    int windowedY{};
    int windowedWidth{};
    int windowedHeight{};
};
