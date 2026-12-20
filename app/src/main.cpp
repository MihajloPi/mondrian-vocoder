// Mondrian desktop: neural digital voice for HF radio.
//   mondrian-desktop [--weights PATH]
//   mondrian-desktop --self-test SPEECH.wav [--weights PATH]
#include <chrono>
#include <cstdio>
#include <cstring>
#include <string>
#include <thread>

#include <GLFW/glfw3.h>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include "engine.h"
#include "settings.h"
#include "ui.h"

static void glfw_error(int code, const char *text) { std::fprintf(stderr, "GLFW error %d: %s\n", code, text); }

// The whole engine without a window: a file through the transmitter, the
// simulated channel and the receiver, in real time, on miniaudio's silent null
// devices. Passes if the receiver locks, reads the callsign and lets go at the end.
static int self_test(const std::string &speech, const std::string &weights_hint) {
    Engine e(true);
    std::string err, w = paths::find_weights(weights_hint);
    if (w.empty() || !e.load_weights(w, err)) { std::fprintf(stderr, "self-test: no weights (%s)\n", err.c_str()); return 1; }
    if (!e.set_station("W1AW", "FN31")) { std::fprintf(stderr, "self-test: set_station failed\n"); return 1; }
    e.set_channel(15, 0, 0, 37);                    // 15 dB SNR, 37 Hz off tune
    EngineConfig c;
    c.mode = Mode::Simulator;
    c.source_file = true;
    c.source_path = speech;
    if (!e.start(c, err)) std::fprintf(stderr, "self-test: %s(going on)\n", err.c_str());
    if (!e.running()) return 1;
    Snapshot s;
    bool locked = false;
    e.set_ptt(true);
    for (int i = 0; i < 60; i++) {                  // 6 s on the air
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        e.snapshot(s);
        locked |= s.status.sync != 0;
    }
    e.set_ptt(false);
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));
    e.snapshot(s);
    auto heard = e.heard();
    e.stop();
    for (auto &l : e.take_log()) std::printf("  %s\n", l.c_str());
    bool ok = locked && !heard.empty() && heard[0].callsign == "W1AW" && heard[0].grid == "FN31" && !s.status.sync;
    std::printf("locked %s, heard %s %s, unlocked after the end %s, codec load %.1f%%\n%s\n", locked ? "yes" : "no",
                heard.empty() ? "nobody" : heard[0].callsign.c_str(), heard.empty() ? "" : heard[0].grid.c_str(),
                s.status.sync ? "no" : "yes", s.dsp_load * 100, ok ? "PASS" : "FAIL");
    return ok ? 0 : 1;
}

static void load_fonts(float scale) {
    ImGuiIO &io = ImGui::GetIO();
#ifdef __APPLE__
    // Retina: rasterise at twice the size and draw at half, so text stays sharp.
    const float raster = 2.0f, size = 15.0f;
    io.FontGlobalScale = 1.0f / raster;
    const char *fonts[] = {"/System/Library/Fonts/Supplemental/Arial.ttf", "/Library/Fonts/Arial.ttf",
                           "/System/Library/Fonts/Helvetica.ttc"};
#elif defined(_WIN32)
    const float raster = scale, size = 16.0f;
    const char *fonts[] = {"C:\\Windows\\Fonts\\segoeui.ttf", "C:\\Windows\\Fonts\\arial.ttf"};
#else
    const float raster = scale, size = 15.0f;
    const char *fonts[] = {"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", "/usr/share/fonts/TTF/DejaVuSans.ttf",
                           "/usr/share/fonts/dejavu-sans-fonts/DejaVuSans.ttf", "/usr/share/fonts/truetype/noto/NotoSans-Regular.ttf",
                           "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf"};
#endif
    for (const char *f : fonts)
        if (paths::exists(f) && io.Fonts->AddFontFromFileTTF(f, size * raster)) return;
    ImFontConfig cfg;
    cfg.SizePixels = 13.0f * raster;
    io.Fonts->AddFontDefault(&cfg);
}

static void theme(float scale) {
    ImGui::StyleColorsDark();
    ImGuiStyle &st = ImGui::GetStyle();
    st.WindowRounding = 0;
    st.FrameRounding = 2;
    st.GrabRounding = 2;
    st.TabRounding = 2;
    st.WindowBorderSize = 1;
    st.FramePadding = ImVec2(6, 4);
    st.ItemSpacing = ImVec2(8, 6);
    ImVec4 *c = st.Colors;
    const ImVec4 ink(0.078f, 0.075f, 0.059f, 1), panel(0.11f, 0.105f, 0.09f, 1), paper(0.953f, 0.937f, 0.894f, 1),
        blue(0.110f, 0.290f, 0.612f, 1), blue_hi(0.17f, 0.38f, 0.74f, 1), red(0.827f, 0.149f, 0.114f, 1),
        yellow(0.949f, 0.776f, 0.106f, 1), line(0.23f, 0.22f, 0.20f, 1);
    c[ImGuiCol_Text] = paper;
    c[ImGuiCol_TextDisabled] = ImVec4(0.60f, 0.58f, 0.54f, 1);
    c[ImGuiCol_WindowBg] = panel;
    c[ImGuiCol_ChildBg] = panel;
    c[ImGuiCol_PopupBg] = ink;
    c[ImGuiCol_Border] = line;
    c[ImGuiCol_FrameBg] = ImVec4(0.17f, 0.16f, 0.14f, 1);
    c[ImGuiCol_FrameBgHovered] = ImVec4(0.22f, 0.21f, 0.18f, 1);
    c[ImGuiCol_FrameBgActive] = ImVec4(0.26f, 0.25f, 0.21f, 1);
    c[ImGuiCol_TitleBg] = ink;
    c[ImGuiCol_TitleBgActive] = ink;
    c[ImGuiCol_MenuBarBg] = ink;
    c[ImGuiCol_CheckMark] = yellow;
    c[ImGuiCol_SliderGrab] = yellow;
    c[ImGuiCol_SliderGrabActive] = ImVec4(1, 0.85f, 0.3f, 1);
    c[ImGuiCol_Button] = blue;
    c[ImGuiCol_ButtonHovered] = blue_hi;
    c[ImGuiCol_ButtonActive] = red;
    c[ImGuiCol_Header] = blue;
    c[ImGuiCol_HeaderHovered] = blue_hi;
    c[ImGuiCol_HeaderActive] = red;
    c[ImGuiCol_Separator] = line;
    c[ImGuiCol_Tab] = ink;
    c[ImGuiCol_TabHovered] = blue_hi;
    c[ImGuiCol_TabSelected] = blue;
    c[ImGuiCol_TabSelectedOverline] = yellow;
    c[ImGuiCol_TabDimmed] = ink;
    c[ImGuiCol_TabDimmedSelected] = ImVec4(0.12f, 0.22f, 0.42f, 1);
    c[ImGuiCol_DockingPreview] = ImVec4(0.949f, 0.776f, 0.106f, 0.5f);
    c[ImGuiCol_DockingEmptyBg] = ink;
    c[ImGuiCol_TableHeaderBg] = ink;
    c[ImGuiCol_ResizeGrip] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ResizeGripHovered] = yellow;
    c[ImGuiCol_ResizeGripActive] = red;
    c[ImGuiCol_NavCursor] = yellow;
    st.ScaleAllSizes(scale);
}

int main(int argc, char **argv) {
    std::string weights, test;
    for (int i = 1; i < argc; i++) {
        if (!std::strcmp(argv[i], "--weights") && i + 1 < argc) weights = argv[++i];
        else if (!std::strcmp(argv[i], "--self-test") && i + 1 < argc) test = argv[++i];
        else if (!std::strcmp(argv[i], "--help") || !std::strcmp(argv[i], "-h")) {
            std::printf("usage: %s [--weights mondrian.bin] [--self-test speech.wav]\n", argv[0]);
            return 0;
        }
    }
    if (!test.empty()) return self_test(test, weights);

    glfwSetErrorCallback(glfw_error);
    if (!glfwInit()) return 1;
#ifdef __APPLE__
    const char *glsl = "#version 150";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#else
    const char *glsl = "#version 130";
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#endif
    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_TRUE);
    GLFWwindow *window = glfwCreateWindow(1440, 900, "Mondrian - neural digital voice for HF", nullptr, nullptr);
    if (!window) { glfwTerminate(); return 1; }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);

    float scale = 1.0f;
#ifndef __APPLE__
    float sx = 1, sy = 1;
    glfwGetWindowContentScale(window, &sx, &sy);
    scale = sx > 0.5f ? sx : 1.0f;
#endif

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
    io.ConfigWindowsMoveFromTitleBarOnly = true;
    load_fonts(scale);
    theme(scale);

    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init(glsl);

    {
        App app(window, weights, scale);
        while (!glfwWindowShouldClose(window) && !app.quit_requested()) {
            glfwPollEvents();
            if (glfwGetWindowAttrib(window, GLFW_ICONIFIED)) {   // minimised: no drawing, the engine runs on
                ImGui_ImplGlfw_Sleep(50);
                continue;
            }
            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplGlfw_NewFrame();
            ImGui::NewFrame();
            app.frame();
            ImGui::Render();

            int w, h;
            glfwGetFramebufferSize(window, &w, &h);
            glViewport(0, 0, w, h);
            glClearColor(0.078f, 0.075f, 0.059f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            // windows dragged out of the main one (multi-viewport, docking branch)
            if (io.ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
                GLFWwindow *backup = glfwGetCurrentContext();
                ImGui::UpdatePlatformWindows();
                ImGui::RenderPlatformWindowsDefault();
                glfwMakeContextCurrent(backup);
            }
            glfwSwapBuffers(window);
        }
    }   // the app (and its audio) closes before the window and GL go

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(window);
    glfwTerminate();
    return 0;
}
