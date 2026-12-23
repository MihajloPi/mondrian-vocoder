// The windows of the app, on a Dear ImGui dockspace.
#ifndef MONDRIAN_APP_SRC_UI_H_
#define MONDRIAN_APP_SRC_UI_H_
#include <memory>
#include <string>

struct GLFWwindow;

class App {
 public:
  App(GLFWwindow* window, const std::string& weights_override, float ui_scale);
  ~App();
  void Frame();  // builds every window for one frame
  bool ViewportsEnabled() const;
  bool QuitRequested() const;

  struct State;

 private:
  std::unique_ptr<State> s_;
};

#endif  // MONDRIAN_APP_SRC_UI_H_
