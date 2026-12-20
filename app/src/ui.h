// The windows of the app, on a Dear ImGui dockspace.
#pragma once
#include <memory>
#include <string>

struct GLFWwindow;

class App {
public:
    App(GLFWwindow *window, const std::string &weights_override, float ui_scale);
    ~App();
    void frame();                 // builds every window for one frame
    bool viewports_enabled() const;
    bool quit_requested() const;

    struct State;
private:
    std::unique_ptr<State> s_;
};
