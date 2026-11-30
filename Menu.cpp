#include "Menu.h"
#include "Config.h"
#include "imgui.h"
#include "imgui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace Menu {

namespace {

constexpr ImU32 kAccentCyan   = IM_COL32(56, 189, 248, 255);  // #38BDF8
constexpr ImU32 kAccentViolet = IM_COL32(139, 92, 246, 255);  // #8B5CF6
constexpr ImVec4 kColBg       = ImVec4(0.071f, 0.078f, 0.102f, 0.94f); // #12141A
constexpr ImVec4 kColChild    = ImVec4(0.094f, 0.106f, 0.141f, 0.96f);
constexpr ImVec4 kColFrame    = ImVec4(0.133f, 0.149f, 0.196f, 1.00f);
constexpr ImVec4 kColBorder   = ImVec4(0.220f, 0.247f, 0.325f, 0.55f);
constexpr ImVec4 kColAccent   = ImVec4(0.220f, 0.741f, 0.973f, 1.00f); // Cyan

// Simple per-id animation state table (fixed-size, zero heap allocs)
struct AnimSlot {
    ImGuiID id = 0;
    float t = 0.0f;
};
AnimSlot s_AnimSlots[64];

float StepAnim(ImGuiID id, bool active, float dt) {
    int freeIdx = -1;
    for (int i = 0; i < 64; ++i) {
        if (s_AnimSlots[i].id == id) {
            const float target = active ? 1.0f : 0.0f;
            s_AnimSlots[i].t += (target - s_AnimSlots[i].t) * std::clamp(dt * 12.0f, 0.0f, 1.0f);
            return s_AnimSlots[i].t;
        }
        if (s_AnimSlots[i].id == 0 && freeIdx < 0) freeIdx = i;
    }
    if (freeIdx >= 0) {
        s_AnimSlots[freeIdx].id = id;
        s_AnimSlots[freeIdx].t = active ? 1.0f : 0.0f;
        return s_AnimSlots[freeIdx].t;
    }
    return active ? 1.0f : 0.0f;
}

bool ToggleSwitch(const char* label, bool* v) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const ImGuiStyle& style = ImGui::GetStyle();
    const float h = ImGui::GetFrameHeight() * 0.86f;
    const float w = h * 1.90f;
    const float radius = h * 0.5f;

    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    const float totalW = ImGui::GetContentRegionAvail().x;
    const ImRect bb(pos, ImVec2(pos.x + totalW, pos.y + std::max(h, labelSize.y) + style.FramePadding.y));

    ImGui::ItemSize(bb, style.FramePadding.y);
    const ImGuiID id = window->GetID(label);
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);
    if (pressed) {
        *v = !(*v);
        ImGui::MarkItemEdited(id);
    }

    const float t = StepAnim(id, *v, ImGui::GetIO().DeltaTime);
    ImDrawList* dl = window->DrawList;

    // Label on the left
    const float textY = bb.Min.y + (bb.GetHeight() - labelSize.y) * 0.5f;
    dl->AddText(ImVec2(bb.Min.x, textY), ImGui::GetColorU32(ImGuiCol_Text), label);

    // Switch pill on the right
    const float pillX = bb.Max.x - w;
    const float pillY = bb.Min.y + (bb.GetHeight() - h) * 0.5f;
    const ImVec2 pillMin(pillX, pillY);
    const ImVec2 pillMax(pillX + w, pillY + h);

    const ImVec4 colOff(0.18f, 0.20f, 0.26f, 1.0f);
    const ImVec4 colOn = hovered ? ImVec4(0.32f, 0.80f, 0.99f, 1.0f) : kColAccent;
    const ImVec4 pillCol(
        colOff.x + (colOn.x - colOff.x) * t,
        colOff.y + (colOn.y - colOff.y) * t,
        colOff.z + (colOn.z - colOff.z) * t,
        1.0f
    );

    dl->AddRectFilled(pillMin, pillMax, ImGui::ColorConvertFloat4ToU32(pillCol), radius);
    dl->AddRect(pillMin, pillMax, ImGui::ColorConvertFloat4ToU32(kColBorder), radius, 0, 1.0f);

    const float knobPad = std::max(2.0f, h * 0.11f);
    const float knobX = pillMin.x + radius + t * (w - h);
    const float knobY = pillMin.y + radius;
    dl->AddCircleFilled(ImVec2(knobX, knobY), radius - knobPad, IM_COL32(245, 248, 255, 255));

    return pressed;
}

bool ColorRow(const char* label, ImVec4* col) {
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight());
    char idBuf[64];
    std::snprintf(idBuf, sizeof(idBuf), "##col_%s", label);
    return ImGui::ColorEdit4(idBuf, &col->x,
        ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_AlphaBar);
}

void DrawFloatingButton(float scale) {
    const ImGuiIO& io = ImGui::GetIO();
    const float btnSize = 54.0f * scale;

    ImGui::SetNextWindowPos(g_Config.floatingBtnPos, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(btnSize, btnSize));

    const ImGuiWindowFlags flags =
        ImGuiWindowFlags_NoTitleBar |
        ImGuiWindowFlags_NoResize |
        ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoSavedSettings;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    if (ImGui::Begin("##FloatingToggle", nullptr, flags)) {
        const ImVec2 p = ImGui::GetWindowPos();
        g_Config.floatingBtnPos = p;

        ImGui::InvisibleButton("##fab", ImVec2(btnSize, btnSize));
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
            ImVec2 delta = io.MouseDelta;
            ImVec2 next(
                std::clamp(p.x + delta.x, 4.0f, std::max(4.0f, io.DisplaySize.x - btnSize - 4.0f)),
                std::clamp(p.y + delta.y, 4.0f, std::max(4.0f, io.DisplaySize.y - btnSize - 4.0f))
            );
            ImGui::SetWindowPos(next);
            g_Config.floatingBtnPos = next;
        } else if (ImGui::IsItemDeactivated() && !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 4.0f)) {
            g_Config.menuOpen = !g_Config.menuOpen;
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 center(p.x + btnSize * 0.5f, p.y + btnSize * 0.5f);
        const float r = btnSize * 0.46f;

        dl->AddCircleFilled(ImVec2(center.x, center.y + 2.0f), r, IM_COL32(0, 0, 0, 120));
        dl->AddCircleFilled(center, r, IM_COL32(18, 20, 26, 235));
        dl->AddCircle(center, r, g_Config.menuOpen ? kAccentCyan : kAccentViolet, 32, 2.0f);

        // Minimalist crosshair/grid glyph
        const float g = r * 0.42f;
        dl->AddLine(ImVec2(center.x - g, center.y), ImVec2(center.x + g, center.y), IM_COL32(235, 242, 255, 255), 1.8f);
        dl->AddLine(ImVec2(center.x, center.y - g), ImVec2(center.x, center.y + g), IM_COL32(235, 242, 255, 255), 1.8f);
    }
    ImGui::End();
    ImGui::PopStyleVar();
}

float s_InitScale = 1.0f;

} // namespace

float ComputeDpiScale() {
    if (!g_Config.autoDpiScale) {
        return std::clamp(g_Config.uiScale, 0.85f, 2.5f);
    }
    return std::clamp(g_Config.uiScale, 0.85f, 2.5f);
}

void ApplyTheme(float initScale) {
    s_InitScale = std::clamp(initScale, 1.0f, 2.5f);
    ImGuiStyle& s = ImGui::GetStyle();
    s = ImGuiStyle();
    s.WindowRounding    = 10.0f;
    s.ChildRounding     = 8.0f;
    s.FrameRounding     = 6.0f;
    s.PopupRounding     = 8.0f;
    s.GrabRounding      = 6.0f;
    s.ScrollbarRounding = 6.0f;
    s.WindowBorderSize  = 1.0f;
    s.ChildBorderSize   = 1.0f;
    s.FrameBorderSize   = 0.0f;
    s.WindowPadding     = ImVec2(12.0f, 12.0f);
    s.FramePadding      = ImVec2(10.0f, 7.0f);
    s.ItemSpacing       = ImVec2(10.0f, 9.0f);
    s.GrabMinSize       = 14.0f;
    s.ScrollbarSize     = 14.0f;
    s.ScaleAllSizes(s_InitScale);

    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg]         = kColBg;
    c[ImGuiCol_ChildBg]          = kColChild;
    c[ImGuiCol_PopupBg]          = kColBg;
    c[ImGuiCol_Border]           = kColBorder;
    c[ImGuiCol_FrameBg]          = kColFrame;
    c[ImGuiCol_FrameBgHovered]   = ImVec4(0.17f, 0.19f, 0.25f, 1.0f);
    c[ImGuiCol_FrameBgActive]    = ImVec4(0.20f, 0.23f, 0.30f, 1.0f);
    c[ImGuiCol_SliderGrab]       = kColAccent;
    c[ImGuiCol_SliderGrabActive] = ImVec4(0.545f, 0.361f, 0.965f, 1.0f);
    c[ImGuiCol_Button]           = kColFrame;
    c[ImGuiCol_ButtonHovered]    = ImVec4(0.18f, 0.21f, 0.28f, 1.0f);
    c[ImGuiCol_ButtonActive]     = kColAccent;
    c[ImGuiCol_CheckMark]        = kColAccent;
    c[ImGuiCol_Text]             = ImVec4(0.94f, 0.96f, 0.99f, 1.0f);
    c[ImGuiCol_TextDisabled]     = ImVec4(0.55f, 0.60f, 0.70f, 1.0f);
}

void Render() {
    const float scale = ComputeDpiScale();
    // Native TTF font was rasterized at s_InitScale -> FontGlobalScale=1.0 at default (razor-sharp!)
    ImGui::GetIO().FontGlobalScale = std::clamp(scale / std::max(0.5f, s_InitScale), 0.5f, 2.5f);

    DrawFloatingButton(scale);

    if (!g_Config.menuOpen) return;

    const ImVec2 disp = ImGui::GetIO().DisplaySize;
    const ImVec2 winSize(std::min(disp.x * 0.82f, 600.0f * scale), std::min(disp.y * 0.84f, 430.0f * scale));
    ImGui::SetNextWindowSize(winSize, ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(disp.x * 0.5f - winSize.x * 0.5f, disp.y * 0.5f - winSize.y * 0.5f), ImGuiCond_FirstUseEver);

    const ImGuiWindowFlags winFlags =
        ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar;

    if (ImGui::Begin("##MainOverlayMenu", &g_Config.menuOpen, winFlags)) {
        // Left Sidebar
        const float sidebarW = 142.0f * scale;
        ImGui::BeginChild("##Sidebar", ImVec2(sidebarW, 0), true);
        {
            ImGui::TextColored(kColAccent, "WR OVERLAY");
            ImGui::TextDisabled("ARM64 Internal");
            ImGui::Separator();

            const char* tabs[5] = { "ESP", "Minimap", "Camera", "Combo", "Settings" };
            for (int i = 0; i < 5; ++i) {
                const bool selected = (g_Config.activeTab == i);
                if (selected) {
                    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.25f, 0.34f, 1.0f));
                    ImGui::PushStyleColor(ImGuiCol_Text, kColAccent);
                }
                if (ImGui::Button(tabs[i], ImVec2(-1.0f, 40.0f * scale))) {
                    g_Config.activeTab = i;
                }
                if (selected) {
                    ImGui::PopStyleColor(2);
                }
            }
        }
        ImGui::EndChild();

        ImGui::SameLine();

        // Right Content Area
        ImGui::BeginChild("##Content", ImVec2(0, 0), true);
        {
            if (g_Config.activeTab == 0) {
                ImGui::TextColored(kColAccent, "World ESP");
                ImGui::Separator();
                ToggleSwitch("Enable World ESP", &g_Config.espEnabled);
                ToggleSwitch("Enemy Only", &g_Config.espEnemyOnly);
                ToggleSwitch("Hero Box", &g_Config.espBox);
                ToggleSwitch("Corner Box Style", &g_Config.espCornerBox);
                ToggleSwitch("Snaplines", &g_Config.espSnapline);
                ToggleSwitch("Health Bar", &g_Config.espHealthBar);
                ToggleSwitch("Health Text", &g_Config.espHealthText);
                ToggleSwitch("Name & Distance", &g_Config.espNameAndDist);
                ToggleSwitch("Show Minion HP", &g_Config.showMinionHp);
                ToggleSwitch("Show Jungle HP", &g_Config.showJungleHp);
                ToggleSwitch("Show Jungle ResId (Debug)", &g_Config.espShowJungleResId);
                ToggleSwitch("Debug Hero Count (5v5)", &g_Config.espDebugHeroCount);
                ToggleSwitch("No Fog (Client FOW Off)", &g_Config.noFogEnabled);
                ToggleSwitch("Kalista E Damage Bar", &g_Config.showKalistaEDamageBar);
                ImGui::SliderFloat("Max Distance", &g_Config.espMaxDistance, 50.0f, 400.0f, "%.0f m");
                ImGui::SliderFloat("Smooth Speed", &g_Config.espSmoothSpeed, 5.0f, 35.0f, "%.1f");
                ImGui::Separator();
                ColorRow("Enemy Box Color", &g_Config.colEnemyBox);
                ColorRow("Ally Box Color", &g_Config.colAllyBox);
                ColorRow("Snapline Color", &g_Config.colSnapline);
            } else if (g_Config.activeTab == 1) {
                ImGui::TextColored(kColAccent, "Minimap Radar");
                ImGui::Separator();
                ToggleSwitch("Enable Minimap ESP", &g_Config.minimapEnabled);
                ToggleSwitch("Enemy Only", &g_Config.minimapEnemyOnly);
                ToggleSwitch("Show Blue & Red on Minimap", &g_Config.minimapShowBlueRed);
                ToggleSwitch("Show Epic Monsters on Minimap", &g_Config.minimapShowEpicMonsters);
                ToggleSwitch("Manual Flip 180 (Auto on Red)", &g_Config.minimapFlipRedSide);
                ToggleSwitch("Show HP Arc", &g_Config.minimapShowHpArc);
                ToggleSwitch("Show Short Name", &g_Config.minimapShowShortName);
                ToggleSwitch("Show Minimap Rect Debug", &g_Config.minimapShowCalibration);
                ToggleSwitch("Show Local World (X, Z)", &g_Config.minimapShowLocalPos);
                ImGui::Separator();
                ImGui::TextDisabled("World Bounds (Auto RectTransform)");
                ImGui::SliderFloat("WorldMinX", &g_Config.worldMinX, -120.0f, 0.0f, "%.1f");
                ImGui::SliderFloat("WorldMaxX", &g_Config.worldMaxX, 0.0f, 120.0f, "%.1f");
                ImGui::SliderFloat("WorldMinZ", &g_Config.worldMinZ, -120.0f, 0.0f, "%.1f");
                ImGui::SliderFloat("WorldMaxZ", &g_Config.worldMaxZ, 0.0f, 120.0f, "%.1f");
                ImGui::SliderFloat("Dot Radius", &g_Config.minimapDotRadius, 3.0f, 14.0f, "%.1f px");
                ColorRow("Minimap Dot Color", &g_Config.colMinimapDot);
            } else if (g_Config.activeTab == 2) {
                ImGui::TextColored(kColAccent, "Camera Zoom");
                ImGui::Separator();
                ToggleSwitch("Enable Camera Zoom", &g_Config.cameraZoomEnabled);
                ImGui::SliderFloat("Zoom Factor", &g_Config.cameraZoomFactor, 1.0f, 2.5f, "%.2fx");
                ImGui::TextDisabled("Restores original camera FOV automatically when disabled.");
            } else if (g_Config.activeTab == 3) {
                ImGui::TextColored(kColAccent, "Auto E (Kalista Rend)");
                ImGui::Separator();
                ToggleSwitch("Enable Auto E", &g_Config.autoEEnabled);
                ToggleSwitch("Auto E Champions", &g_Config.autoEChampions);
                ToggleSwitch("Auto E Jungle (Epic Priority)", &g_Config.autoEJungle);
                ToggleSwitch("Auto E Minions", &g_Config.autoEMinions);
                ImGui::SliderFloat("E Range", &g_Config.autoERange, 5.0f, 16.0f, "%.1f m");
                ImGui::SliderFloat("Damage Safety Margin", &g_Config.autoESafetyMargin, 70.0f, 120.0f, "%.0f%%");
                ImGui::Separator();
                ImGui::TextDisabled("Epic Monster Cap (Dragon / Baron / Herald)");
                ToggleSwitch("Cap Before Armor", &g_Config.epicCapBeforeArmor);
                ImGui::SliderFloat("Epic Multiplier", &g_Config.epicMonsterMultiplier, 0.25f, 1.00f, "%.2fx");
                ImGui::SliderFloat("Epic E Cap Override", &g_Config.epicECapOverride, 0.0f, 1200.0f, "%.0f (0=Auto)");
                ImGui::Separator();
                ImGui::TextDisabled("Buff Verification (Practice Mode)");
                ToggleSwitch("Debug Buff & Attr Inspector", &g_Config.debugBuffInspector);
                ImGui::InputInt("Spear Buff ResId (0=Auto)", &g_Config.kalistaSpearBuffId);
                ImGui::SliderInt("Buff Stack Offset", &g_Config.kalistaBuffStackOffset, 0x18, 0x50, "0x%X");
                ImGui::Separator();
                ImGui::TextColored(kColAccent, "Nidalee Auto Combo (Killable Only)");
                ImGui::Separator();
                ToggleSwitch("Enable Nidalee Auto Combo", &g_Config.nidaleeAutoCombo);
                ToggleSwitch("Auto Combo Champions", &g_Config.nidaleeAutoChampions);
                ToggleSwitch("Auto Combo Jungle", &g_Config.nidaleeAutoJungle);
                ToggleSwitch("Show Nidalee Damage Bar", &g_Config.nidaleeShowDamageBar);
                ToggleSwitch("Draw W Max Range", &g_Config.nidaleeDrawWRange);
                ToggleSwitch("Show Debug State", &g_Config.nidaleeDebugOverlay);
                ImGui::SliderFloat("Hunted W Range", &g_Config.nidaleeHuntedWRange, 4.0f, 11.0f, "%.1f m");
                ImGui::SliderFloat("Safety Margin (%)", &g_Config.nidaleeSafetyMargin, 70.0f, 120.0f, "%.0f%%");
                const char* sbItems[] = { "Off", "Sheen (100% BaseAD)", "Lich Bane (75% BaseAD + 50% AP)" };
                ImGui::Combo("Spellblade Proc", &g_Config.nidaleeSpellbladeMode, sbItems, 3);
                ImGui::SliderFloat("Delay R->W (ms)", &g_Config.nidaleeDelayRW, 0.0f, 200.0f, "%.0f ms");
                ImGui::SliderFloat("W Fallback (ms)", &g_Config.nidaleeWFallbackDelayMs, 100.0f, 500.0f, "%.0f ms");
                ImGui::SliderFloat("Delay E->Q (ms)", &g_Config.nidaleeDelayEQ, 0.0f, 50.0f, "%.0f ms");
                ImGui::SliderFloat("Delay Q->AA (ms)", &g_Config.nidaleeDelayQAA, 0.0f, 100.0f, "%.0f ms");
                ImGui::InputInt("Hunted Buff ResId (0=Auto)", &g_Config.nidaleeHuntedBuffId);
                ImGui::InputInt("Cougar Q SkillId (0=Auto)", &g_Config.nidaleeCougarQSkillId);
            } else if (g_Config.activeTab == 4) {
                ImGui::TextColored(kColAccent, "Settings & 120Hz");
                ImGui::Separator();
                ToggleSwitch("Unlock 120Hz", &g_Config.unlock120Hz);
                if (g_Config.unlock120Hz) {
                    const int fpsOpts[3] = { 60, 90, 120 };
                    const char* fpsLbls[3] = { "60 FPS", "90 FPS", "120 FPS" };
                    for (int k = 0; k < 3; ++k) {
                        if (k > 0) ImGui::SameLine();
                        const bool sel = (g_Config.targetFps == fpsOpts[k]);
                        if (sel) ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.16f, 0.25f, 0.34f, 1.0f));
                        if (ImGui::Button(fpsLbls[k], ImVec2(90.0f * scale, 32.0f * scale))) {
                            g_Config.targetFps = fpsOpts[k];
                        }
                        if (sel) ImGui::PopStyleColor();
                    }
                }
                ToggleSwitch("Show FPS / Frame Time", &g_Config.showFpsCounter);
                ImGui::Separator();
                ImGui::SliderFloat("UI Scale", &g_Config.uiScale, 0.85f, 2.5f, "%.2fx");
                if (ImGui::Button("Hide Menu", ImVec2(150.0f * scale, 0))) {
                    g_Config.menuOpen = false;
                }
            }
        }
        ImGui::EndChild();
    }
    ImGui::End();
}

} // namespace Menu
