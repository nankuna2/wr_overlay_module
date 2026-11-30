#include "Offsets.h"
#include "Config.h"
#include "Menu.h"
#include "ESP.h"
#include "Camera.h"
#include "KalistaAutoE.h"
#include "NidaleeCombo.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "imgui_impl_opengl3.h"
#if defined(__aarch64__)
#include "And64InlineHook.hpp"
#endif

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <android/input.h>
#include <android/log.h>
#include <dlfcn.h>
#include <pthread.h>
#include <unistd.h>
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <mutex>
#include <thread>

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO,  "WROverlay", __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, "WROverlay", __VA_ARGS__)

namespace {

using FnEglSwapBuffers = EGLBoolean (*)(EGLDisplay, EGLSurface);
FnEglSwapBuffers g_OrigEglSwapBuffers = nullptr;
bool g_ImGuiReady = false;
int g_FrameCount = 0;
float g_InputWidth = 0.0f;
float g_InputHeight = 0.0f;

struct TouchEvent {
    float x;
    float y;
    int32_t action;
};
std::mutex g_TouchMutex;
std::mutex g_RenderMutex;
TouchEvent g_TouchQueue[64];
int g_TouchCount = 0;

uintptr_t FindModuleBase(const char* moduleName, bool preferLast = false) {
    FILE* f = std::fopen("/proc/self/maps", "r");
    if (!f) return 0;

    char line[512];
    uintptr_t base = 0;
    while (std::fgets(line, sizeof(line), f)) {
        if (std::strstr(line, moduleName) && std::strstr(line, " 00000000 ")) {
            uintptr_t start = 0;
            if (std::sscanf(line, "%lx-", &start) == 1) {
                base = start;
                if (!preferLast) break;
            }
        }
    }
    std::fclose(f);
    return base;
}

void RenderOverlayFrame(EGLDisplay dpy, EGLSurface surface) {
    std::unique_lock<std::mutex> renderLock(g_RenderMutex, std::try_to_lock);
    if (!renderLock.owns_lock()) return;

    if (dpy != eglGetCurrentDisplay() || surface != eglGetCurrentSurface(EGL_DRAW)) return;

    EGLint width = 0, height = 0;
    eglQuerySurface(dpy, surface, EGL_WIDTH, &width);
    eglQuerySurface(dpy, surface, EGL_HEIGHT, &height);
    if (width < 1000 || height < 500) return;

    if (!g_ImGuiReady) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.LogFilename = nullptr;

        const float shortSide = static_cast<float>(std::min(width, height));
        const float initScale = std::clamp(shortSide / 720.0f, 1.0f, 2.5f);
        g_Config.uiScale = initScale;

        // Load crisp Android system Roboto font at native scaled size (no blurry upscaling)
        ImFont* font = nullptr;
        if (access("/system/fonts/Roboto-Regular.ttf", R_OK) == 0) {
            font = io.Fonts->AddFontFromFileTTF("/system/fonts/Roboto-Regular.ttf", 18.0f * initScale);
        }
        if (!font) {
            ImFontConfig cfg{};
            cfg.SizePixels = 16.0f * initScale;
            io.Fonts->AddFontDefault(&cfg);
        }

        Menu::ApplyTheme(initScale);
        ImGui_ImplOpenGL3_Init("#version 300 es");
        g_ImGuiReady = true;
        LOGI("ImGui OpenGL ES 3 initialized (%dx%d, initScale=%.2fx).", width, height, initScale);
    }

    if (width > 0 && height > 0) {
        static double s_LastTime = 0.0;
        struct timespec ts{};
        clock_gettime(CLOCK_MONOTONIC, &ts);
        const double now = static_cast<double>(ts.tv_sec) + static_cast<double>(ts.tv_nsec) * 1e-9;
        float dt = (s_LastTime > 0.0) ? static_cast<float>(now - s_LastTime) : (1.0f / 60.0f);
        s_LastTime = now;
        if (dt < 0.001f || dt > 0.1f) dt = 1.0f / 60.0f;

        ImGuiIO& io = ImGui::GetIO();
        io.DisplaySize = ImVec2(static_cast<float>(width), static_cast<float>(height));
        io.DeltaTime = dt;

        {
            std::lock_guard<std::mutex> lock(g_TouchMutex);
            const float sx = (g_InputWidth  > 1.0f) ? (static_cast<float>(width)  / g_InputWidth)  : 1.0f;
            const float sy = (g_InputHeight > 1.0f) ? (static_cast<float>(height) / g_InputHeight) : 1.0f;
            for (int i = 0; i < g_TouchCount; ++i) {
                const TouchEvent& ev = g_TouchQueue[i];
                io.AddMousePosEvent(ev.x * sx, ev.y * sy);
                if (ev.action == AMOTION_EVENT_ACTION_DOWN || ev.action == AMOTION_EVENT_ACTION_POINTER_DOWN) {
                    io.AddMouseButtonEvent(0, true);
                } else if (ev.action == AMOTION_EVENT_ACTION_UP || ev.action == AMOTION_EVENT_ACTION_POINTER_UP || ev.action == AMOTION_EVENT_ACTION_CANCEL) {
                    io.AddMouseButtonEvent(0, false);
                }
            }
            g_TouchCount = 0;
        }

        if (ImGuiContext* ctx = ImGui::GetCurrentContext()) {
            if (ctx->WithinFrameScope) {
                ImGui::EndFrame();
            }
        }

        ImGui_ImplOpenGL3_NewFrame();
        ImGui::NewFrame();

        static bool s_LastUnlock120 = false;
        static bool s_SwapInit = false;
        if (!s_SwapInit || s_LastUnlock120 != g_Config.unlock120Hz) {
            eglSwapInterval(dpy, g_Config.unlock120Hz ? 0 : 1);
            s_LastUnlock120 = g_Config.unlock120Hz;
            s_SwapInit = true;
        }

        KalistaAutoE::Update(static_cast<float>(width), static_cast<float>(height), g_InputWidth, g_InputHeight);
        NidaleeCombo::Update();
        ESP::Render();
        Menu::Render();

        ImGui::Render();

        GLint prevFbo = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &prevFbo);
        GLboolean prevMask[4] = { GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE };
        glGetBooleanv(GL_COLOR_WRITEMASK, prevMask);

        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        glViewport(0, 0, width, height);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glColorMask(prevMask[0], prevMask[1], prevMask[2], prevMask[3]);
        glBindFramebuffer(GL_FRAMEBUFFER, static_cast<GLuint>(prevFbo));

        ++g_FrameCount;
        if (g_FrameCount == 1 || (g_FrameCount % 300) == 0) {
            LOGI("Rendered frame %d (%dx%d)", g_FrameCount, width, height);
        }
    }
}

#if defined(__aarch64__)
EGLBoolean HookEglSwapBuffers(EGLDisplay dpy, EGLSurface surface) {
    RenderOverlayFrame(dpy, surface);
    return g_OrigEglSwapBuffers(dpy, surface);
}

using FnInitMotionEvent = void (*)(void*, const AInputEvent*, const void*);
FnInitMotionEvent g_OrigInitMotionEvent = nullptr;

void HookInitMotionEvent(void* self, const AInputEvent* event, const void* msg) {
    if (g_OrigInitMotionEvent) {
        g_OrigInitMotionEvent(self, event, msg);
    }
    if (g_ImGuiReady && event) {
        const int32_t action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
        const float x = AMotionEvent_getX(event, 0);
        const float y = AMotionEvent_getY(event, 0);
        std::lock_guard<std::mutex> lock(g_TouchMutex);
        if (g_TouchCount < 64) {
            g_TouchQueue[g_TouchCount++] = { x, y, action };
        }
    }
}
#endif

void InitThread() {
    LOGI("WROverlay loaded in pid=%d", getpid());

    uintptr_t il2cppBase = 0;
    for (int i = 0; i < 40 && il2cppBase == 0; ++i) {
        il2cppBase = FindModuleBase(Offsets::kIl2CppModule, true);
        if (!il2cppBase) usleep(250000);
    }
    uintptr_t unityBase  = FindModuleBase(Offsets::kUnityModule, true);
    uintptr_t engineBase = FindModuleBase(Offsets::kEngineModule, true);
    LOGI("Bases: libil2cpp.so=0x%lx libunity.so=0x%lx libFEProj.so=0x%lx", il2cppBase, unityBase, engineBase);

    ESP::Init(il2cppBase, engineBase);
    Camera::Init(unityBase, il2cppBase);
    KalistaAutoE::Init(il2cppBase);
    NidaleeCombo::Init(il2cppBase);
    LOGI("NativeMainCamera=0x%lx", Camera::GetNativeMainCamera());
    LOGI("Ready (PAC/BTI-safe external hook mode: awaiting eglSwapBuffers/MotionEvent/SkillUIUpdate)");
}

} // namespace

extern "C" __attribute__((visibility("default")))
void WROverlay_SetBases(uintptr_t il2cppBase, uintptr_t unityBase, uintptr_t engineBase) {
    if (il2cppBase) {
        ESP::Init(il2cppBase, engineBase);
        KalistaAutoE::Init(il2cppBase);
        NidaleeCombo::Init(il2cppBase);
    }
    if (unityBase || il2cppBase) {
        Camera::Init(unityBase, il2cppBase);
    }
    LOGI("Bases set externally: libil2cpp=0x%lx libunity=0x%lx libFEProj=0x%lx", il2cppBase, unityBase, engineBase);
}

extern "C" __attribute__((visibility("default")))
void WROverlay_RenderFrame(EGLDisplay dpy, EGLSurface surface) {
    RenderOverlayFrame(dpy, surface);
}

extern "C" __attribute__((visibility("default")))
void WROverlay_OnSkillUIUpdate(uintptr_t skillUILogicThis) {
    KalistaAutoE::OnSkillUIUpdate(skillUILogicThis);
    NidaleeCombo::OnSkillUIUpdate(skillUILogicThis);
    NidaleeCombo::ApplyFrameRateOnGameThread();
    ESP::UpdateMinimapRectOnGameThread();
}

extern "C" __attribute__((visibility("default")))
void WROverlay_OnCameraPreUpdate() {
    Camera::PreUpdateRestore();
}

extern "C" __attribute__((visibility("default")))
void WROverlay_OnCameraUpdate() {
    Camera::Update();
    Camera::UpdateViewProjOnGameThread();
}

extern "C" __attribute__((visibility("default")))
void WROverlay_SetInputSize(float w, float h) {
    g_InputWidth = w;
    g_InputHeight = h;
    LOGI("InputSize set to %.0fx%.0f", w, h);
}

extern "C" __attribute__((visibility("default")))
void WROverlay_OnMotionEvent(const AInputEvent* event) {
    if (!g_ImGuiReady || !event) return;
    const int32_t action = AMotionEvent_getAction(event) & AMOTION_EVENT_ACTION_MASK;
    const float x = AMotionEvent_getX(event, 0);
    const float y = AMotionEvent_getY(event, 0);

    std::lock_guard<std::mutex> lock(g_TouchMutex);
    if (g_TouchCount < 64) {
        g_TouchQueue[g_TouchCount++] = { x, y, action };
    }
}

extern "C" __attribute__((visibility("default")))
int WROverlay_PopCastTap(float* outX, float* outY) {
    float x = 0.0f, y = 0.0f;
    if (KalistaAutoE::PopPendingCastTap(x, y)) {
        if (outX) *outX = x;
        if (outY) *outY = y;
        return 1;
    }
    return 0;
}

__attribute__((constructor))
static void OnLoad() {
    std::thread(InitThread).detach();
}
