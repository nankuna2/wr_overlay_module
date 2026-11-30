#pragma once
#include "imgui.h"

struct OverlayConfig {
    // Menu state
    bool menuOpen = true;
    int activeTab = 0; // 0: ESP, 1: Minimap, 2: Camera, 3: Auto E, 4: Settings
    float uiScale = 1.0f;
    bool autoDpiScale = true;
    ImVec2 floatingBtnPos = ImVec2(340.0f, 24.0f);

    // World ESP
    bool espEnabled = true;
    bool espEnemyOnly = true;
    bool espBox = true;
    bool espCornerBox = true;
    bool espSnapline = false;
    bool espHealthBar = true;
    bool espHealthText = true;
    bool espNameAndDist = true;
    bool espDebugHeroCount = true;
    bool noFogEnabled = true;
    float espMaxDistance = 250.0f;
    float espSmoothSpeed = 24.0f; // Exponential smoothing tuned for 120Hz (no trailing lag)

    ImVec4 colEnemyBox   = ImVec4(0.95f, 0.28f, 0.35f, 1.00f);
    ImVec4 colAllyBox    = ImVec4(0.22f, 0.78f, 0.95f, 1.00f);
    ImVec4 colSnapline   = ImVec4(0.95f, 0.28f, 0.35f, 0.65f);
    ImVec4 colText       = ImVec4(0.96f, 0.97f, 0.99f, 1.00f);

    // Minimap Radar (100% internal RectTransform bounds + auto Blue/Red camp detection)
    bool minimapEnabled = true;
    bool minimapEnemyOnly = true;
    bool minimapShowBlueRed = true;
    bool minimapShowEpicMonsters = true;
    bool minimapShowCalibration = false; // Show Minimap Rect Debug outline
    bool minimapShowLocalPos = true;
    bool minimapFlipRedSide = false;     // Manual override (auto-flips when LocalCamp == RED)
    bool minimapShowHpArc = true;
    bool minimapShowShortName = true;
    float minimapDotRadius = 6.5f;
    ImVec4 colMinimapDot = ImVec4(1.00f, 0.25f, 0.32f, 1.00f);

    // World bounds for Wild Rift map (calibrated to center + Blue/Red fountain)
    float worldMinX = -59.0f;
    float worldMaxX =  59.0f;
    float worldMinZ = -59.0f;
    float worldMaxZ =  59.0f;

    // Camera Zoom
    bool cameraZoomEnabled = false;
    float cameraZoomFactor = 1.45f; // 1.0x .. 2.5x

    // Minion & Jungle ESP + Kalista E Damage Indicator
    bool showMinionHp = true;
    bool showJungleHp = true;
    bool espShowJungleResId = false;
    bool showKalistaEDamageBar = true;
    bool debugBuffInspector = false;

    // Kalista Auto E (Rend)
    bool autoEEnabled = true;
    bool autoEChampions = true;
    bool autoEJungle = true;
    bool autoEMinions = true;
    float autoERange = 11.5f;          // Wild Rift world meters (~1150 units)
    float autoESafetyMargin = 100.0f;  // % of computed damage required to trigger (70..120%)
    int kalistaSpearBuffId = 0;        // 0 = auto-match Kalista E buffs (31344xxx), or exact resId
    int kalistaBuffStackOffset = 0x20; // Verified live: ActorBuff + 0x20 = stackCount, + 0x24 = maxStackCount

    // Kalista E (Rend) Wild Rift 4-rank damage table (index 0..3 = Lv 1..4)
    float kalistaEBaseDmg[5]       = { 25.0f, 40.0f, 55.0f, 70.0f, 85.0f };
    float kalistaEBaseAdRatio      = 0.70f;
    float kalistaEExtraDmg[5]      = { 12.0f, 18.0f, 24.0f, 30.0f, 36.0f };
    float kalistaEExtraAdRatio[5]  = { 0.25f, 0.30f, 0.35f, 0.40f, 0.45f };

    // Epic Monster (Dragon, Baron, Herald) E Damage Cap & Multiplier
    float epicMonsterMultiplier    = 0.50f;
    float epicMonsterDamageCap[4]  = { 250.0f, 350.0f, 450.0f, 550.0f };
    float epicECapOverride         = 0.0f;  // 0 = use level table; >0 = manual cap override
    bool  epicCapBeforeArmor       = true;  // true: cap RawDamage before Armor; false: cap after Armor

    // Nidalee Auto Combo (Killable Only, 0ms Game-Thread State Machine)
    bool  nidaleeAutoCombo         = false;
    bool  nidaleeAutoChampions     = true;
    bool  nidaleeAutoJungle        = true;
    bool  nidaleeShowDamageBar     = true;
    bool  nidaleeDrawWRange        = true;
    bool  nidaleeDebugOverlay      = false;
    float nidaleeHuntedWRange      = 6.3f;   // Hunted Cougar W Pounce max range (6.3m)
    float nidaleeNormalWRange      = 3.75f;  // Unhunted Cougar W Pounce range
    float nidaleeERange            = 3.2f;   // Cougar E Swipe range (~320 units)
    float nidaleeSafetyMargin      = 100.0f; // 70% .. 120%
    float nidaleeDelayRW           = 0.0f;   // ms (0..200) zero-latency R -> W
    float nidaleeDelayWE           = 150.0f; // ms (unused in WaitWDamage)
    float nidaleeWFallbackDelayMs  = 220.0f; // ms (100..500) fallback if shielded/healed
    float nidaleeDelayEQ           = 0.0f;   // ms (0..50) E -> Q instant follow-up
    float nidaleeDelayQAA          = 0.0f;   // ms (0..100) Q -> AA instant follow-up
    int   nidaleeHuntedBuffId      = 0;      // 0 = auto-detect, or set exact Hunted resId from Debug
    int   nidaleeCougarQSkillId    = 0;      // 0 = auto-detect, or set exact Cougar Q mainID from Debug
    int   nidaleeSpellbladeMode    = 0;      // 0 = Off, 1 = Sheen (1.0 BaseAD), 2 = Lich Bane (0.75 BaseAD + 0.50 AP)

    // Nidalee Cougar W -> E -> Q damage tables by R level (1..4)
    float nidaleeWBase[4]          = { 55.0f, 90.0f, 125.0f, 160.0f };
    float nidaleeWRatioAP          = 0.30f;
    float nidaleeEBase[4]          = { 70.0f, 130.0f, 190.0f, 250.0f };
    float nidaleeERatioAP          = 0.40f;
    float nidaleeERatioBonusAD     = 0.70f;
    float nidaleeQBase[4]          = { 10.0f, 45.0f, 80.0f, 115.0f };
    float nidaleeQRatioAD          = 0.75f;
    float nidaleeQRatioAP          = 0.40f;
    float nidaleeQMissingHpMult    = 1.00f;  // up to +100% by missing HP
    float nidaleeQHuntedMult       = 1.30f;  // +30% Hunted Takedown bonus

    // 120Hz Display & Performance HUD
    bool  unlock120Hz              = true;
    int   targetFps                = 120;    // 60 / 90 / 120
    bool  showFpsCounter           = true;
};

inline OverlayConfig g_Config;
