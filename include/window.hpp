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
    static void pollEvents();

  private:
    GLFWwindow* handle{ nullptr };
};
