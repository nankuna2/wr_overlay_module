#include "ESP.h"
#include "Camera.h"
#include "Offsets.h"
#include "Config.h"
#include "KalistaAutoE.h"
#include "NidaleeCombo.h"
#include "Math.h"
#include "imgui.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace ESP {

namespace {

uintptr_t s_Il2CppBase = 0;
uintptr_t s_EngineBase = 0;

struct InternalMinimapRect {
    bool valid = false;
    float minX = 0.0f;
    float maxX = 0.0f;
    float unityMinY = 0.0f;
    float unityMaxY = 0.0f;
};
std::mutex s_MinimapRectMutex;
InternalMinimapRect s_MinimapRect{};
std::atomic<uint32_t> s_MinimapTick{0};

struct FakeVec3Array4 {
    uintptr_t klass = 0;
    uintptr_t monitor = 0;
    uintptr_t bounds = 0;
    uintptr_t max_length = 4;
    Math::Vector3 data[4]{};
};

struct UnityVec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct SmoothSlot {
    int32_t objId = 0;
    Math::Vector3 pos{};
    bool active = false;
};
SmoothSlot s_SmoothSlots[128];

struct HeroFowSlot {
    int32_t objId = 0;
    Math::Vector3 lastPos{};
    bool valid = false;
};
HeroFowSlot s_HeroFowCache[16];

void UpdateHeroFowCache(int32_t objId, const Math::Vector3& pos) {
    if (objId == 0 || !pos.IsFinite()) return;
    for (int i = 0; i < 16; ++i) {
        if (s_HeroFowCache[i].valid && s_HeroFowCache[i].objId == objId) {
            s_HeroFowCache[i].lastPos = pos;
            return;
        }
    }
    for (int i = 0; i < 16; ++i) {
        if (!s_HeroFowCache[i].valid) {
            s_HeroFowCache[i] = { objId, pos, true };
            return;
        }
    }
}

bool GetHeroFowCache(int32_t objId, Math::Vector3& outPos) {
    if (objId == 0) return false;
    for (int i = 0; i < 16; ++i) {
        if (s_HeroFowCache[i].valid && s_HeroFowCache[i].objId == objId) {
            outPos = s_HeroFowCache[i].lastPos;
            return true;
        }
    }
    return false;
}

struct HeroSnapshot {
    int32_t objId = 0;
    bool isEnemy = true;
    bool isFow = false;
    float hp = 0.0f;
    float maxHp = 1000.0f;
    float armor = 0.0f;
    int spearStacks = 0;
    float rendDmg = 0.0f;
    bool isHunted = false;
    float nidaleeDmg = 0.0f;
    float edgeDist = 9999.0f;
    Math::Vector3 pos{};
};

struct UnitSnapshot {
    int32_t objId = 0;
    int32_t resId = 0;
    bool isJungle = false;
    bool isEpic = false;
    float hp = 0.0f;
    float maxHp = 500.0f;
    float armor = 0.0f;
    int spearStacks = 0;
    float rendDmg = 0.0f;
    bool isHunted = false;
    float nidaleeDmg = 0.0f;
    float edgeDist = 9999.0f;
    Math::Vector3 pos{};
};

struct FrameSnapshot {
    bool hasLocal = false;
    int32_t localCamp = 0;
    Math::Vector3 localPos{};
    bool hasMatrix = false;
    Math::Matrix4x4 vp{};
    KalistaAutoE::LocalState kalista{};
    NidaleeCombo::LocalNidaleeState nidalee{};
    int heroCount = 0;
    HeroSnapshot heroes[Offsets::kMaxHeroes];
    int heroesFound = 0;
    int enemyFound = 0;
    int skipNull = 0;
    int skipDead = 0;
    int skipAllyDead = 0;
    int skipPos = 0;
    int skipVis = 0;
    int renderedEnemies = 0;
    int skipW2S = 0;
    int unitCount = 0;
    UnitSnapshot units[Offsets::kMaxUnits];
    uintptr_t debugTargetActor = 0;
    float debugTargetDist = 9999.0f;
    float debugTargetHp = 0.0f;
    float debugTargetArmor = 0.0f;
};

inline bool IsValidPtr(uintptr_t addr) {
    const uintptr_t untagged = addr & 0x00FFFFFFFFFFFFFFULL;
    return untagged >= 0x100000ULL && untagged < 0x00007FFFFFFFFFFFULL;
}

template <typename T>
inline T ReadMem(uintptr_t addr) {
    if (!IsValidPtr(addr)) return T{};
    T val{};
    std::memcpy(&val, reinterpret_cast<const void*>(addr), sizeof(T));
    return val;
}

Math::Vector3 SmoothByObjId(int32_t objId, const Math::Vector3& rawPos, float dt) {
    int slotIdx = -1;
    int freeIdx = -1;
    for (int i = 0; i < 128; ++i) {
        if (s_SmoothSlots[i].active && s_SmoothSlots[i].objId == objId) {
            slotIdx = i;
            break;
        }
        if (!s_SmoothSlots[i].active && freeIdx < 0) freeIdx = i;
    }
    if (slotIdx < 0) {
        slotIdx = (freeIdx >= 0) ? freeIdx : 0;
        s_SmoothSlots[slotIdx] = { objId, rawPos, true };
        return rawPos;
    }

    SmoothSlot& s = s_SmoothSlots[slotIdx];
    if (s.pos.DistanceTo(rawPos) > 8.0f) {
        // Flash / Recall / Respawn: snap immediately
        s.pos = rawPos;
        return rawPos;
    }

    const float speed = std::clamp(g_Config.espSmoothSpeed, 5.0f, 35.0f);
    const float alpha = 1.0f - std::exp(-dt * speed);
    s.pos.x += (rawPos.x - s.pos.x) * alpha;
    s.pos.y += (rawPos.y - s.pos.y) * alpha;
    s.pos.z += (rawPos.z - s.pos.z) * alpha;
    return s.pos;
}

inline void DrawTextShadow(ImDrawList* dl, ImVec2 pos, ImU32 col, const char* text) {
    dl->AddText(ImVec2(pos.x + 1.0f, pos.y + 1.0f), IM_COL32(0, 0, 0, 210), text);
    dl->AddText(pos, col, text);
}

enum class JungleKind {
    Normal = 0,
    Blue,
    Red,
    Dragon,
    Baron,
    Herald
};

struct JungleMonsterInfo {
    const char* name;
    const char* shortTag;
    ImU32 color;
    JungleKind kind;
    bool known;
};

JungleMonsterInfo GetJungleMonsterInfo(int32_t resId, bool isEpic) {
    // Verified live on FY233291004F Practice Mode
    switch (resId) {
        case 201402: return { "BLUE",    "B",  IM_COL32(59, 130, 246, 255),  JungleKind::Blue,   true }; // #3B82F6
        case 201401: return { "RED",     "R",  IM_COL32(239, 68, 68, 255),   JungleKind::Red,    true }; // #EF4444
        case 830501: return { "GROMP",   "G",  IM_COL32(74, 222, 128, 255),  JungleKind::Normal, true };
        case 830202:
        case 830201: return { "WOLVES",  "W",  IM_COL32(148, 163, 184, 255), JungleKind::Normal, true };
        case 830402:
        case 830401: return { "RAPTORS", "RP", IM_COL32(251, 146, 60, 255),  JungleKind::Normal, true };
        case 830302:
        case 830301: return { "KRUGS",   "K",  IM_COL32(214, 211, 209, 255), JungleKind::Normal, true };
        case 831101: return { "CRAB",    "C",  IM_COL32(45, 212, 191, 255),  JungleKind::Normal, true };
        default: break;
    }

    const int32_t prefix = resId / 100;
    if (prefix == 2029) {
        return { "BARON", "BR", IM_COL32(168, 85, 247, 255), JungleKind::Baron, true }; // #A855F7
    }
    if (prefix == 2034 || prefix == 2030) {
        return { "HERALD", "H", IM_COL32(232, 121, 249, 255), JungleKind::Herald, true };
    }
    if (isEpic) {
        return { "DRAGON", "D", IM_COL32(245, 158, 11, 255), JungleKind::Dragon, true }; // Gold/Orange
    }
    return { nullptr, "?", IM_COL32(226, 232, 240, 255), JungleKind::Normal, false };
}

inline ImU32 HealthColor(float ratio) {
    ratio = std::clamp(ratio, 0.0f, 1.0f);
    int r = 0, g = 0;
    if (ratio >= 0.5f) {
        const float k = (1.0f - ratio) * 2.0f;
        r = static_cast<int>(k * 245.0f);
        g = static_cast<int>(230.0f - k * 15.0f);
    } else {
        const float k = ratio * 2.0f;
        r = 235;
        g = static_cast<int>(55.0f + k * 160.0f);
    }
    return IM_COL32(r, g, 55, 255);
}

void DrawCornerBox(ImDrawList* dl, ImVec2 tl, ImVec2 br, ImU32 col, float thickness) {
    const float w = br.x - tl.x;
    const float h = br.y - tl.y;
    const float cw = w * 0.25f;
    const float ch = h * 0.25f;
    const ImU32 shadow = IM_COL32(0, 0, 0, 170);

    auto line = [&](ImVec2 a, ImVec2 b) {
        dl->AddLine(ImVec2(a.x + 1.0f, a.y + 1.0f), ImVec2(b.x + 1.0f, b.y + 1.0f), shadow, thickness);
        dl->AddLine(a, b, col, thickness);
    };

    line(tl, ImVec2(tl.x + cw, tl.y));
    line(tl, ImVec2(tl.x, tl.y + ch));
    line(ImVec2(br.x, tl.y), ImVec2(br.x - cw, tl.y));
    line(ImVec2(br.x, tl.y), ImVec2(br.x, tl.y + ch));
    line(ImVec2(tl.x, br.y), ImVec2(tl.x + cw, br.y));
    line(ImVec2(tl.x, br.y), ImVec2(tl.x, br.y - ch));
    line(br, ImVec2(br.x - cw, br.y));
    line(br, ImVec2(br.x, br.y - ch));
}

bool ReadViewProjOnce(Math::Matrix4x4& outVP) {
    if (Camera::GetCachedViewProj(outVP)) {
        return true;
    }
    const uintptr_t cam = Camera::GetNativeMainCamera();
    if (!IsValidPtr(cam)) return false;
    outVP = ReadMem<Math::Matrix4x4>(cam + Offsets::Camera::NativeViewProj);
    return outVP.IsFinite();
}

// Single-pass memory snapshot at start of frame (no duplicate reads during draw)
void CaptureFrameSnapshot(FrameSnapshot& out, float dt, ImVec2 screenSize) {
    out.heroCount = 0;
    out.heroesFound = 0;
    out.enemyFound = 0;
    out.skipNull = 0;
    out.skipDead = 0;
    out.skipAllyDead = 0;
    out.skipPos = 0;
    out.skipVis = 0;
    out.renderedEnemies = 0;
    out.skipW2S = 0;
    out.unitCount = 0;
    out.hasLocal = false;
    out.hasMatrix = false;
    out.debugTargetActor = 0;
    out.debugTargetDist = 9999.0f;

    if (!IsValidPtr(s_Il2CppBase)) return;

    const uintptr_t fevisiKlass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::EntityManager::FEVisiTypeInfo);
    if (!IsValidPtr(fevisiKlass)) return;
    const uintptr_t fevisiStat = ReadMem<uintptr_t>(fevisiKlass + Offsets::EntityManager::KlassStaticFields);
    if (!IsValidPtr(fevisiStat)) return;

    {
        static bool s_WasNoFog = false;
        if (g_Config.noFogEnabled || s_WasNoFog) {
            const uint8_t recVal = g_Config.noFogEnabled ? 1 : 0;
            std::memcpy(reinterpret_cast<void*>(fevisiStat + Offsets::EntityManager::AlwaysShowForRecorder), &recVal, 1);
            const uintptr_t battle = ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::FEVisiBattle);
            const uintptr_t battleFow = IsValidPtr(battle) ? ReadMem<uintptr_t>(battle + Offsets::EntityManager::BattleToBattleFow) : 0;
            const uintptr_t nativeFow = IsValidPtr(battleFow) ? ReadMem<uintptr_t>(battleFow + Offsets::EntityManager::BattleFowNativeInst) : 0;
            if (IsValidPtr(nativeFow)) {
                const uint8_t fowEnabled = g_Config.noFogEnabled ? 0 : 1;
                std::memcpy(reinterpret_cast<void*>(nativeFow + Offsets::EntityManager::NativeFowEnabled), &fowEnabled, 1);
            }
            s_WasNoFog = g_Config.noFogEnabled;
        }
    }

    out.kalista = KalistaAutoE::QueryLocalState(screenSize.x, screenSize.y);
    if (g_Config.nidaleeAutoCombo || g_Config.nidaleeShowDamageBar || g_Config.nidaleeDebugOverlay) {
        out.nidalee = NidaleeCombo::QueryLocalState();
    }
    if (!out.kalista.valid) return;
    if (g_Config.nidaleeShowDamageBar || g_Config.nidaleeDebugOverlay || g_Config.nidaleeAutoCombo) {
        out.nidalee = NidaleeCombo::QueryLocalState();
    }
    const uintptr_t localPtr   = out.kalista.localActor;
    const uintptr_t heroVtable = out.kalista.heroVtable;
    out.localCamp = ReadMem<int32_t>(localPtr + Offsets::Hero::Camp);
    if (out.kalista.pos.IsFinite()) {
        out.localPos = out.kalista.pos;
        out.hasLocal = true;
    }

    if (g_Config.espEnabled || g_Config.showMinionHp || g_Config.showJungleHp || g_Config.nidaleeAutoCombo) {
        out.hasMatrix = ReadViewProjOnce(out.vp);
        if (out.hasMatrix) {
            NidaleeCombo::SetViewProj(out.vp, screenSize.x, screenSize.y);
        }
    }

    const bool wantNeutral = g_Config.showJungleHp || g_Config.debugBuffInspector ||
                             (g_Config.minimapEnabled && (g_Config.minimapShowBlueRed || g_Config.minimapShowEpicMonsters));
    const bool wantUnits   = g_Config.showMinionHp || wantNeutral;

    const uintptr_t teams[3] = {
        ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::EnemyTeam),
        ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::MyTeam),
        ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::NeutralTeam)
    };

    // Scan NeutralTeam FIRST so jungle monsters are never crowded out by lane minions
    const int teamOrder[3] = { 2, 0, 1 };
    for (int ord = 0; ord < 3; ++ord) {
        const int tIdx = teamOrder[ord];
        const bool isNeutral = (tIdx == 2);
        const bool isEnemy   = (tIdx == 0);
        if (isNeutral && !wantNeutral) continue;

        const uintptr_t teamPtr = teams[tIdx];
        if (!IsValidPtr(teamPtr)) continue;

        const uintptr_t members = ReadMem<uintptr_t>(teamPtr + Offsets::EntityManager::TeamMembers);
        if (!IsValidPtr(members)) continue;
        const uintptr_t listObj = ReadMem<uintptr_t>(members + Offsets::EntityManager::ShellListInnerList);
        if (!IsValidPtr(listObj)) continue;
        const uintptr_t vec = ReadMem<uintptr_t>(listObj + Offsets::EntityManager::ShellListVector);
        if (!IsValidPtr(vec)) continue;

        const uintptr_t vecBegin = ReadMem<uintptr_t>(vec);
        const uintptr_t vecEnd   = ReadMem<uintptr_t>(vec + sizeof(uintptr_t));
        if (!IsValidPtr(vecBegin) || !IsValidPtr(vecEnd) || vecEnd <= vecBegin) continue;

        const int32_t rawCount = static_cast<int32_t>((vecEnd - vecBegin) / sizeof(uintptr_t));
        const int32_t count = std::min(rawCount, 512);

        for (int i = 0; i < count; ++i) {
            const uintptr_t actor = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(i) * sizeof(uintptr_t));
            if (!IsValidPtr(actor)) {
                ++out.skipNull;
                continue;
            }
            if (actor == localPtr) {
                ++out.heroesFound;
                continue;
            }

            const int32_t resIdPre = ReadMem<int32_t>(actor + Offsets::Hero::ResId);
            const bool isHero = (ReadMem<uintptr_t>(actor + Offsets::Hero::VTable) == heroVtable) ||
                                (!isNeutral && resIdPre >= 10001 && resIdPre <= 10999);
            if (!isHero && !wantUnits) continue;
            if (!isNeutral && !isHero && !isEnemy) continue; // Skip allied minions/wards
            if (!isNeutral && !isHero && !g_Config.showMinionHp && !g_Config.debugBuffInspector) continue;

            const uintptr_t attr = ReadMem<uintptr_t>(actor + Offsets::Hero::AttrPtr);
            if (!IsValidPtr(attr)) {
                if (isHero) ++out.skipNull;
                continue;
            }

            if (isNeutral) {
                const bool isMonster = (ReadMem<uint8_t>(attr + Offsets::Attr::MonsterByte) & 0x3) != 0;
                if (!isMonster) continue;
            }

            const float hp = static_cast<float>(ReadMem<int64_t>(attr + Offsets::Attr::CurHpFix64)) / 16384.0f;
            const bool actorDead = isHero
                ? (!std::isfinite(hp) || hp <= 0.5f)
                : (!std::isfinite(hp) || KalistaAutoE::IsActorDead(attr, hp));
            if (actorDead) {
                if (isHero) {
                    if (isEnemy) ++out.skipDead;
                    else ++out.skipAllyDead;
                }
                continue;
            }

            const int32_t objId = ReadMem<int32_t>(actor + Offsets::Hero::HeroId);
            const int32_t resId = resIdPre;

            const uintptr_t trans = ReadMem<uintptr_t>(actor + Offsets::Hero::TransformPtr);
            Math::Vector3 rawPos{};
            bool hasValidPos = false;
            if (IsValidPtr(trans)) {
                rawPos = {
                    ReadMem<int32_t>(trans + Offsets::Hero::TransPosX) / 16384.0f,
                    ReadMem<int32_t>(trans + Offsets::Hero::TransPosY) / 16384.0f,
                    ReadMem<int32_t>(trans + Offsets::Hero::TransPosZ) / 16384.0f
                };
                const bool zeroPos = (rawPos.x == 0.0f && rawPos.y == 0.0f && rawPos.z == 0.0f);
                hasValidPos = rawPos.IsFinite() && !zeroPos;
            }

            bool usedFow = false;
            if (hasValidPos) {
                if (isHero && !isNeutral) UpdateHeroFowCache(objId, rawPos);
            } else if (isHero && !isNeutral && GetHeroFowCache(objId, rawPos)) {
                hasValidPos = true;
                usedFow = true;
            }
            if (!hasValidPos) {
                if (isHero) ++out.skipPos;
                continue;
            }

            if (isHero && !isNeutral) {
                ++out.heroesFound;
                if (isEnemy) ++out.enemyFound;
            }
            const bool isEpic = isNeutral && KalistaAutoE::IsEpicMonsterAttr(attr);
            const float maxHp = std::max(1.0f, KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMaxHp, hp));
            const float armor = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrArmor, 0.0f);

            int stacks = 0;
            float rendDmg = 0.0f;
            if ((isEnemy || isNeutral) && g_Config.showKalistaEDamageBar && out.kalista.eLevel > 0) {
                stacks = KalistaAutoE::GetActorSpearStacks(actor);
                if (stacks > 0) {
                    rendDmg = KalistaAutoE::ComputeRendDamage(
                        out.kalista.eLevel, out.kalista.ad, stacks, armor,
                        out.kalista.armorPenFlat, out.kalista.armorPenPercent, isEpic
                    );
                }
            }

            if (g_Config.debugBuffInspector && (isEnemy || isNeutral) && out.hasLocal) {
                const float d = out.localPos.DistanceTo(rawPos);
                if (d < out.debugTargetDist) {
                    out.debugTargetDist = d;
                    out.debugTargetActor = actor;
                    out.debugTargetHp = hp;
                    out.debugTargetArmor = armor;
                }
            }

            const float targetRadius = NidaleeCombo::ReadBoundingRadius(attr);
            const float localRadius = out.nidalee.valid ? out.nidalee.boundingRadius : 0.65f;
            const float edgeDist = out.hasLocal
                ? NidaleeCombo::CalcEdgeDistanceXZ(out.localPos, localRadius, rawPos, targetRadius)
                : 9999.0f;

            if (isHero && !isNeutral && out.heroCount < Offsets::kMaxHeroes) {
                HeroSnapshot& h = out.heroes[out.heroCount++];
                h.objId = objId;
                h.isEnemy = isEnemy;
                h.isFow = usedFow;
                h.hp = hp;
                h.maxHp = maxHp;
                h.armor = armor;
                h.spearStacks = stacks;
                h.rendDmg = rendDmg;
                h.isHunted = false;
                h.nidaleeDmg = 0.0f;
                h.edgeDist = edgeDist;
                if (isEnemy && out.nidalee.valid && (g_Config.nidaleeShowDamageBar || g_Config.nidaleeDebugOverlay)) {
                    h.isHunted = NidaleeCombo::HasHuntedBuff(actor);
                    if (h.isHunted) {
                        const float mr = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMagicDef, 30.0f);
                        h.nidaleeDmg = NidaleeCombo::ComputeComboDamage(
                            std::max(1, out.nidalee.r.level), out.nidalee.ap, out.nidalee.ad,
                            out.nidalee.magicPenFlat, out.nidalee.magicPenPercent,
                            hp, maxHp, mr, true
                        ).total;
                    }
                }
                h.pos = SmoothByObjId(objId, rawPos, dt);
            } else if (!isHero && out.unitCount < Offsets::kMaxUnits) {
                if ((isNeutral && wantNeutral) || (!isNeutral && g_Config.showMinionHp && maxHp > 10.0f)) {
                    UnitSnapshot& u = out.units[out.unitCount++];
                    u.objId = objId;
                    u.resId = resId;
                    u.isJungle = isNeutral;
                    u.isEpic = isEpic;
                    u.hp = hp;
                    u.maxHp = maxHp;
                    u.armor = armor;
                    u.spearStacks = stacks;
                    u.rendDmg = rendDmg;
                    u.isHunted = false;
                    u.nidaleeDmg = 0.0f;
                    u.edgeDist = edgeDist;
                    if (isNeutral && out.nidalee.valid && (g_Config.nidaleeShowDamageBar || g_Config.nidaleeDebugOverlay)) {
                        u.isHunted = NidaleeCombo::HasHuntedBuff(actor);
                        if (u.isHunted) {
                            const float mr = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMagicDef, 30.0f);
                            u.nidaleeDmg = NidaleeCombo::ComputeComboDamage(
                                std::max(1, out.nidalee.r.level), out.nidalee.ap, out.nidalee.ad,
                                out.nidalee.magicPenFlat, out.nidalee.magicPenPercent,
                                hp, maxHp, mr, true
                            ).total;
                        }
                    }
                    u.pos = SmoothByObjId(objId, rawPos, dt);
                }
            }
        }
    }
}

bool GetLiveMinimapScreenRect(ImVec2 screenSize, ImVec2& outTL, float& outSize) {
    InternalMinimapRect r{};
    {
        std::lock_guard<std::mutex> lock(s_MinimapRectMutex);
        r = s_MinimapRect;
    }
    if (!r.valid || screenSize.y <= 10.0f) return false;
    const float w = r.maxX - r.minX;
    const float h = r.unityMaxY - r.unityMinY;
    if (w < 40.0f || h < 40.0f || w > screenSize.x || h > screenSize.y) return false;
    // Unity Screen Space Y=0 at bottom -> ImGui Y=0 at top
    const float imguiTopY = screenSize.y - r.unityMaxY;
    outTL = ImVec2(r.minX, imguiTopY);
    outSize = std::max(w, h);
    return true;
}

void DrawMinimapCalibration(ImDrawList* dl, const FrameSnapshot& snap, ImVec2 screenSize, bool hasRect, ImVec2 mmTL, float mmSize) {
    if (g_Config.minimapShowCalibration && hasRect) {
        const ImVec2 br(mmTL.x + mmSize, mmTL.y + mmSize);
        const ImVec2 mid(mmTL.x + mmSize * 0.5f, mmTL.y + mmSize * 0.5f);

        dl->AddRectFilled(mmTL, br, IM_COL32(56, 189, 248, 22), 2.0f);
        dl->AddRect(mmTL, br, IM_COL32(56, 189, 248, 235), 2.0f, 0, 2.0f);
        dl->AddLine(ImVec2(mid.x - 8.0f, mid.y), ImVec2(mid.x + 8.0f, mid.y), IM_COL32(56, 189, 248, 200), 1.2f);
        dl->AddLine(ImVec2(mid.x, mid.y - 8.0f), ImVec2(mid.x, mid.y + 8.0f), IM_COL32(56, 189, 248, 200), 1.2f);
        char dbg[64];
        std::snprintf(dbg, sizeof(dbg), "RECT %.0f,%.0f %.0fx%.0f (%s)",
                      mmTL.x, mmTL.y, mmSize, mmSize,
                      (snap.localCamp == Offsets::Minimap::kCampRed) ? "RED" : "BLUE");
        DrawTextShadow(dl, ImVec2(std::max(4.0f, mmTL.x + 6.0f), std::max(4.0f, mmTL.y + 6.0f)), IM_COL32(56, 189, 248, 255), dbg);
    }

    if ((g_Config.minimapShowLocalPos || g_Config.minimapShowCalibration) && snap.hasLocal) {
        char buf[64];
        std::snprintf(buf, sizeof(buf), "Local World: X=%.2f  Z=%.2f", snap.localPos.x, snap.localPos.z);
        const ImVec2 ts = ImGui::CalcTextSize(buf);
        const float px = hasRect ? (mmTL.x + mmSize + 10.0f) : 16.0f;
        const float py = hasRect ? std::max(6.0f, mmTL.y + 6.0f) : 10.0f;
        const ImVec2 pos(px, py);
        dl->AddRectFilled(ImVec2(pos.x - 6.0f, pos.y - 3.0f),
                          ImVec2(pos.x + ts.x + 6.0f, pos.y + ts.y + 3.0f),
                          IM_COL32(18, 20, 26, 200), 4.0f);
        DrawTextShadow(dl, pos, IM_COL32(56, 189, 248, 255), buf);
    }
    (void)screenSize;
}

void DrawHpBarWithRend(
    ImDrawList* dl,
    ImVec2 bMin,
    ImVec2 bMax,
    float hp,
    float maxHp,
    float rendDmg,
    int spearStacks,
    bool showHpText,
    bool showRendBar,
    const char* extraTag
) {
    const float barW = bMax.x - bMin.x;
    const float hpRatio = std::clamp(hp / std::max(1.0f, maxHp), 0.0f, 1.0f);
    const float margin = std::clamp(g_Config.autoESafetyMargin, 50.0f, 120.0f) * 0.01f;
    const bool isKillable = showRendBar && (spearStacks > 0) && (rendDmg * margin >= hp);

    const ImU32 borderCol = isKillable ? IM_COL32(255, 230, 60, 255) : IM_COL32(0, 0, 0, 220);
    dl->AddRectFilled(ImVec2(bMin.x - 1.5f, bMin.y - 1.5f), ImVec2(bMax.x + 1.5f, bMax.y + 1.5f), borderCol);
    dl->AddRectFilled(bMin, bMax, IM_COL32(24, 26, 32, 225));
    dl->AddRectFilled(bMin, ImVec2(bMin.x + barW * hpRatio, bMax.y), HealthColor(hpRatio));

    if (showRendBar && spearStacks > 0 && rendDmg > 0.0f) {
        const float dmgOnBar = std::min(rendDmg, hp);
        const float dmgRatio = std::clamp(dmgOnBar / std::max(1.0f, maxHp), 0.0f, hpRatio);
        const float fillEndX = bMin.x + barW * hpRatio;
        const float dmgStartX = std::max(bMin.x, fillEndX - barW * dmgRatio);
        const ImU32 rendCol = isKillable ? IM_COL32(255, 255, 210, 245) : IM_COL32(255, 210, 45, 230);
        dl->AddRectFilled(ImVec2(dmgStartX, bMin.y), ImVec2(fillEndX, bMax.y), rendCol);
    }

    const float centerX = (bMin.x + bMax.x) * 0.5f;
    float textY = bMin.y;

    if (showHpText) {
        char hpBuf[32];
        if (extraTag && extraTag[0]) {
            std::snprintf(hpBuf, sizeof(hpBuf), "%s %.0f", extraTag, hp);
        } else {
            std::snprintf(hpBuf, sizeof(hpBuf), "%.0f", hp);
        }
        const ImVec2 ts = ImGui::CalcTextSize(hpBuf);
        textY -= ts.y + 1.0f;
        DrawTextShadow(dl, ImVec2(centerX - ts.x * 0.5f, textY),
                       ImGui::ColorConvertFloat4ToU32(g_Config.colText), hpBuf);
    }

    if (isKillable) {
        const char* killTxt = "KILL";
        const ImVec2 ts = ImGui::CalcTextSize(killTxt);
        DrawTextShadow(dl, ImVec2(centerX - ts.x * 0.5f, textY - ts.y - 1.0f),
                       IM_COL32(255, 235, 50, 255), killTxt);
    }
}

void DrawDebugBuffInspector(ImDrawList* dl, const FrameSnapshot& snap) {
    if (!g_Config.debugBuffInspector) return;
    const ImVec2 pos(20.0f, 300.0f);
    char lines[16][128];
    int n = 0;

    std::snprintf(lines[n++], 128, "[Kalista Debug] AD=%.1f MP=%.0f Pen=%.0f/%.0f%% E_Lv=%d Ready=%d",
                  snap.kalista.ad, snap.kalista.mp,
                  snap.kalista.armorPenFlat,
                  (snap.kalista.armorPenPercent <= 1.0f ? snap.kalista.armorPenPercent * 100.0f : snap.kalista.armorPenPercent),
                  snap.kalista.eLevel, snap.kalista.eReady ? 1 : 0);
    std::snprintf(lines[n++], 128, "E_UI=0x%lx SpearId=%d Off=0x%X Margin=%.0f%%",
                  static_cast<unsigned long>(snap.kalista.eSkillUILogic),
                  g_Config.kalistaSpearBuffId, g_Config.kalistaBuffStackOffset, g_Config.autoESafetyMargin);

    if (snap.debugTargetActor) {
        const int spears = KalistaAutoE::GetActorSpearStacks(snap.debugTargetActor);
        const float rawCalc = KalistaAutoE::ComputeRendDamage(
            snap.kalista.eLevel, snap.kalista.ad, spears, snap.debugTargetArmor,
            snap.kalista.armorPenFlat, snap.kalista.armorPenPercent
        );
        const float margin = std::clamp(g_Config.autoESafetyMargin, 50.0f, 130.0f) * 0.01f;
        const float finalDmg = rawCalc * margin;
        std::snprintf(lines[n++], 128, "HP=%.0f | Spears=%d | CalcDmg=%.1f | Arm=%.1f %s",
                      snap.debugTargetHp, spears, finalDmg, snap.debugTargetArmor,
                      (spears > 0 && finalDmg >= snap.debugTargetHp) ? "[KILL]" : "");
        KalistaAutoE::DebugBuffEntry buffs[64]{};
        const int bCount = KalistaAutoE::CollectActorBuffs(snap.debugTargetActor, buffs, 64);
        std::snprintf(lines[n++], 128, "Active Buffs (%d total, showing Kalista/stackable):", bCount);
        for (int i = 0; i < bCount && n < 15; ++i) {
            const bool isKal = (buffs[i].resId / 1000) == Offsets::Buff::kKalistaEPrefix;
            if (isKal || buffs[i].maxStackCount > 1) {
                std::snprintf(lines[n++], 128, "  %sid=%d stk=%d/%d lv=%d",
                              isKal ? "[E] " : "",
                              buffs[i].resId, buffs[i].stackCount, buffs[i].maxStackCount, buffs[i].level);
            }
        }
    } else {
        std::snprintf(lines[n++], 128, "Target: none in range");
    }

    float maxW = 240.0f;
    const float lineH = ImGui::GetTextLineHeightWithSpacing();
    for (int i = 0; i < n; ++i) {
        maxW = std::max(maxW, ImGui::CalcTextSize(lines[i]).x);
    }
    dl->AddRectFilled(ImVec2(pos.x - 8.0f, pos.y - 6.0f),
                      ImVec2(pos.x + maxW + 10.0f, pos.y + n * lineH + 6.0f),
                      IM_COL32(14, 16, 22, 220), 6.0f);
    dl->AddRect(ImVec2(pos.x - 8.0f, pos.y - 6.0f),
                ImVec2(pos.x + maxW + 10.0f, pos.y + n * lineH + 6.0f),
                IM_COL32(56, 189, 248, 180), 6.0f);
    for (int i = 0; i < n; ++i) {
        DrawTextShadow(dl, ImVec2(pos.x, pos.y + i * lineH), IM_COL32(235, 240, 248, 255), lines[i]);
    }
}

void DrawFpsCounter(ImDrawList* dl, ImVec2 screenSize) {
    if (!g_Config.showFpsCounter) return;
    static float s_SmoothDt = 1.0f / 60.0f;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.25f);
    s_SmoothDt += (dt - s_SmoothDt) * 0.12f;
    const float fps = 1.0f / std::max(0.001f, s_SmoothDt);
    const float ms  = s_SmoothDt * 1000.0f;

    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.0f FPS | %.1f ms", fps, ms);
    const ImVec2 ts = ImGui::CalcTextSize(buf);
    const ImVec2 pos(screenSize.x - ts.x - 16.0f, 10.0f);
    dl->AddRectFilled(ImVec2(pos.x - 8.0f, pos.y - 4.0f),
                      ImVec2(pos.x + ts.x + 8.0f, pos.y + ts.y + 4.0f),
                      IM_COL32(14, 16, 22, 200), 6.0f);
    const ImU32 col = (fps >= 100.0f) ? IM_COL32(74, 222, 128, 255)
                    : (fps >= 55.0f)  ? IM_COL32(56, 189, 248, 255)
                                      : IM_COL32(251, 146, 60, 255);
    DrawTextShadow(dl, pos, col, buf);
}

void DrawNidaleeDebugOverlay(ImDrawList* dl, const FrameSnapshot& snap) {
    if (!g_Config.nidaleeDebugOverlay || !snap.nidalee.valid) return;
    const ImVec2 pos(20.0f, 440.0f);
    char lines[6][128];
    int n = 0;
    const auto& ns = snap.nidalee;
    const float curDist = NidaleeCombo::GetCurrentTargetDist();
    float wAimX = 0.0f, wAimZ = 0.0f;
    int32_t wTgtId = 0;
    NidaleeCombo::GetLastWAim(wAimX, wAimZ, wTgtId);
    NidaleeCombo::ComboDamageBreakdown dbgDmg{};
    float dbgTgtHp = 0.0f;
    NidaleeCombo::GetLastDamageDebug(dbgDmg, dbgTgtHp);
    std::snprintf(lines[n++], 128, "Form=%c | State=%s | StepDrop=%.0f | Dist=%.2fm",
                  ns.isCougarForm ? 'C' : 'H',
                  NidaleeCombo::GetComboStateName(),
                  NidaleeCombo::GetLastStepHpDrop(),
                  (curDist < 900.0f ? curDist : 0.0f));
    std::snprintf(lines[n++], 128, "W=%.0f E=%.0f Q=%.0f Proc=%.0f | Total=%.0f / HP=%.0f (MR=%.1f)",
                  dbgDmg.dmgW, dbgDmg.dmgE, dbgDmg.dmgQ, dbgDmg.dmgProc,
                  dbgDmg.total, dbgTgtHp, dbgDmg.effectiveMR);
    std::snprintf(lines[n++], 128, "W_Aim=(%.2f, %.2f) | Tgt=%d | W/E/Q=%d%d%d | Abort=%s",
                  wAimX, wAimZ, wTgtId,
                  ns.w.ready ? 1 : 0, ns.e.ready ? 1 : 0, ns.q.ready ? 1 : 0,
                  NidaleeCombo::GetLastAbortReason());
    for (int i = 0; i < snap.heroCount && n < 6; ++i) {
        if (!snap.heroes[i].isEnemy) continue;
        std::snprintf(lines[n++], 128, "Enemy#%d HP=%.0f Hunted=%d ComboDmg=%.0f %s",
                      snap.heroes[i].objId, snap.heroes[i].hp, snap.heroes[i].isHunted ? 1 : 0,
                      snap.heroes[i].nidaleeDmg,
                      (snap.heroes[i].isHunted && snap.heroes[i].nidaleeDmg >= snap.heroes[i].hp) ? "[KILL]" : "");
    }
    float maxW = 260.0f;
    const float lineH = ImGui::GetTextLineHeightWithSpacing();
    for (int i = 0; i < n; ++i) maxW = std::max(maxW, ImGui::CalcTextSize(lines[i]).x);
    dl->AddRectFilled(ImVec2(pos.x - 8.0f, pos.y - 6.0f),
                      ImVec2(pos.x + maxW + 10.0f, pos.y + n * lineH + 6.0f),
                      IM_COL32(14, 16, 22, 220), 6.0f);
    dl->AddRect(ImVec2(pos.x - 8.0f, pos.y - 6.0f),
                ImVec2(pos.x + maxW + 10.0f, pos.y + n * lineH + 6.0f),
                IM_COL32(168, 85, 247, 180), 6.0f);
    for (int i = 0; i < n; ++i) {
        DrawTextShadow(dl, ImVec2(pos.x, pos.y + i * lineH), IM_COL32(235, 240, 248, 255), lines[i]);
    }
}

} // namespace

void Init(uintptr_t il2cppBase, uintptr_t engineBase) {
    s_Il2CppBase = il2cppBase;
    s_EngineBase = engineBase;
}

void UpdateMinimapRectOnGameThread() {
#if defined(__aarch64__)
    if (!IsValidPtr(s_Il2CppBase)) return;
    if ((s_MinimapTick.fetch_add(1, std::memory_order_relaxed) & 15u) != 0u) return;

    const uintptr_t klass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::Minimap::MiniMapCtrlTypeInfo);
    if (!IsValidPtr(klass)) return;
    const uintptr_t stat = ReadMem<uintptr_t>(klass + Offsets::EntityManager::KlassStaticFields);
    if (!IsValidPtr(stat)) return;
    const uintptr_t mm = ReadMem<uintptr_t>(stat + Offsets::Minimap::NormalMiniMapStaticOff);
    if (!IsValidPtr(mm)) return;

    const uintptr_t rawImg = ReadMem<uintptr_t>(mm + Offsets::Minimap::MapRawImageOff);
    const uintptr_t rt     = ReadMem<uintptr_t>(mm + Offsets::Minimap::MapRectTransformOff);
    if (!IsValidPtr(rawImg) || !IsValidPtr(rt)) return;

    using FnGetPtr = uintptr_t (*)(uintptr_t);
    using FnGetCorners = void (*)(uintptr_t, void*);
    using FnW2S = UnityVec2 (*)(uintptr_t, Math::Vector3);

    auto fnGetCanvas   = reinterpret_cast<FnGetPtr>(s_Il2CppBase + Offsets::Minimap::GraphicGetCanvasRVA);
    auto fnGetWorldCam = reinterpret_cast<FnGetPtr>(s_Il2CppBase + Offsets::Minimap::CanvasGetWorldCameraRVA);
    auto fnGetCorners  = reinterpret_cast<FnGetCorners>(s_Il2CppBase + Offsets::Minimap::RectTransGetWorldCorners);
    auto fnW2S         = reinterpret_cast<FnW2S>(s_Il2CppBase + Offsets::Minimap::RectUtilWorldToScreenPt);

    const uintptr_t canvas = fnGetCanvas(rawImg);
    if (!IsValidPtr(canvas)) return;
    const uintptr_t uiCam = fnGetWorldCam(canvas);

    FakeVec3Array4 arr{};
    arr.max_length = 4;
    fnGetCorners(rt, &arr);

    const UnityVec2 bl = fnW2S(uiCam, arr.data[0]);
    const UnityVec2 tr = fnW2S(uiCam, arr.data[2]);
    if (std::isfinite(bl.x) && std::isfinite(bl.y) && std::isfinite(tr.x) && std::isfinite(tr.y) &&
        (tr.x - bl.x) > 40.0f && (tr.y - bl.y) > 40.0f) {
        std::lock_guard<std::mutex> lock(s_MinimapRectMutex);
        s_MinimapRect.valid = true;
        s_MinimapRect.minX = bl.x;
        s_MinimapRect.maxX = tr.x;
        s_MinimapRect.unityMinY = bl.y;
        s_MinimapRect.unityMaxY = tr.y;
    }
#endif
}

void Render() {
    ImDrawList* dl = ImGui::GetBackgroundDrawList();
    if (!dl) return;

    const ImVec2 screenSize = ImGui::GetIO().DisplaySize;
    DrawFpsCounter(dl, screenSize);

    const bool needRead = g_Config.espEnabled || g_Config.minimapEnabled ||
                          g_Config.minimapShowCalibration || g_Config.minimapShowLocalPos ||
                          g_Config.showMinionHp || g_Config.showJungleHp ||
                          g_Config.debugBuffInspector || g_Config.nidaleeDebugOverlay;
    if (!needRead) return;

    FrameSnapshot snap{};
    CaptureFrameSnapshot(snap, ImGui::GetIO().DeltaTime, screenSize);

    ImVec2 mmTL{};
    float mmSize = 0.0f;
    const bool hasMinimapRect = GetLiveMinimapScreenRect(screenSize, mmTL, mmSize);
    const bool flipRed = (snap.localCamp == Offsets::Minimap::kCampRed) || g_Config.minimapFlipRedSide;

    DrawMinimapCalibration(dl, snap, screenSize, hasMinimapRect, mmTL, mmSize);
    DrawDebugBuffInspector(dl, snap);
    DrawNidaleeDebugOverlay(dl, snap);

    if (g_Config.espEnabled && g_Config.nidaleeDrawWRange && snap.hasLocal && snap.hasMatrix && snap.nidalee.valid) {
        constexpr int kSegs = 56;
        auto drawWorldCircle = [&](float radiusMeters, ImU32 col, float thickness) {
            if (radiusMeters <= 0.2f) return;
            const float totalR = snap.nidalee.boundingRadius + radiusMeters;
            ImVec2 prevPt{};
            bool hasPrev = false;
            for (int s = 0; s <= kSegs; ++s) {
                const float ang = (6.2831853f * static_cast<float>(s)) / static_cast<float>(kSegs);
                Math::Vector3 wp{
                    snap.localPos.x + std::cos(ang) * totalR,
                    snap.localPos.y,
                    snap.localPos.z + std::sin(ang) * totalR
                };
                ImVec2 sp{};
                if (Math::WorldToScreen(wp, snap.vp, screenSize, sp)) {
                    if (hasPrev) {
                        dl->AddLine(prevPt, sp, col, thickness);
                    }
                    prevPt = sp;
                    hasPrev = true;
                } else {
                    hasPrev = false;
                }
            }
        };
        drawWorldCircle(g_Config.nidaleeHuntedWRange, IM_COL32(56, 189, 248, 175), 1.8f);
        drawWorldCircle(g_Config.nidaleeNormalWRange, IM_COL32(255, 255, 255, 95), 1.2f);
    }

    for (int i = 0; i < snap.heroCount; ++i) {
        const HeroSnapshot& h = snap.heroes[i];
        const float hpRatio = std::clamp(h.hp / std::max(1.0f, h.maxHp), 0.0f, 1.0f);

        char nameBuf[32];
        std::snprintf(nameBuf, sizeof(nameBuf), h.isFow ? "Hero#%d[FOW]" : "Hero#%d", h.objId);

        // 1. World ESP (from single-pass smoothed snapshot)
        if (g_Config.espEnabled && snap.hasMatrix && (!g_Config.espEnemyOnly || h.isEnemy)) {
            const float dist = snap.hasLocal ? snap.localPos.DistanceTo(h.pos) : 0.0f;
            if (dist <= g_Config.espMaxDistance) {
                Math::Vector3 headPos = h.pos;
                headPos.y += 2.1f;

                ImVec2 foot2D{}, head2D{};
                if (Math::WorldToScreen(h.pos, snap.vp, screenSize, foot2D) &&
                    Math::WorldToScreen(headPos, snap.vp, screenSize, head2D)) {
                    if (h.isEnemy) ++snap.renderedEnemies;
                    const float boxH = std::max(18.0f, std::fabs(foot2D.y - head2D.y));
                    const float boxW = boxH * 0.56f;
                    const ImVec2 tl(foot2D.x - boxW * 0.5f, head2D.y);
                    const ImVec2 br(foot2D.x + boxW * 0.5f, foot2D.y);

                    const ImU32 boxCol = ImGui::ColorConvertFloat4ToU32(
                        h.isEnemy ? g_Config.colEnemyBox : g_Config.colAllyBox);

                    if (g_Config.espSnapline) {
                        dl->AddLine(
                            ImVec2(screenSize.x * 0.5f, screenSize.y),
                            foot2D,
                            ImGui::ColorConvertFloat4ToU32(g_Config.colSnapline),
                            1.2f
                        );
                    }

                    if (g_Config.espBox) {
                        if (g_Config.espCornerBox) {
                            DrawCornerBox(dl, tl, br, boxCol, 1.8f);
                        } else {
                            dl->AddRect(ImVec2(tl.x + 1, tl.y + 1), ImVec2(br.x + 1, br.y + 1), IM_COL32(0, 0, 0, 160), 2.0f, 0, 1.5f);
                            dl->AddRect(tl, br, boxCol, 2.0f, 0, 1.5f);
                        }
                    }

                    if (g_Config.espHealthBar) {
                        const float barW = std::max(44.0f, boxW);
                        const float barH = 5.0f;
                        const ImVec2 bMin(foot2D.x - barW * 0.5f, tl.y - barH - 4.0f);
                        const ImVec2 bMax(foot2D.x + barW * 0.5f, tl.y - 4.0f);
                        const bool useNidBar = h.isEnemy && h.isHunted && g_Config.nidaleeShowDamageBar && h.nidaleeDmg > 0.0f;
                        const float barDmg = useNidBar ? h.nidaleeDmg : h.rendDmg;
                        const int barStk   = useNidBar ? 1 : h.spearStacks;
                        const bool showBar = useNidBar || (g_Config.showKalistaEDamageBar && h.isEnemy);
                        DrawHpBarWithRend(dl, bMin, bMax, h.hp, h.maxHp, barDmg, barStk,
                                          g_Config.espHealthText, showBar, nullptr);

                        if (useNidBar) {
                            const float nidMargin = std::clamp(g_Config.nidaleeSafetyMargin, 70.0f, 120.0f) * 0.01f;
                            if (h.nidaleeDmg * nidMargin >= h.hp) {
                                char killBuf[40];
                                const bool inRange = (h.edgeDist <= g_Config.nidaleeHuntedWRange);
                                if (inRange) {
                                    std::snprintf(killBuf, sizeof(killBuf), "KILL (IN RANGE)");
                                } else {
                                    std::snprintf(killBuf, sizeof(killBuf), "KILL (OUT RANGE: %.1fm)", h.edgeDist);
                                }
                                const ImVec2 kts = ImGui::CalcTextSize(killBuf);
                                const ImU32 kCol = inRange ? IM_COL32(255, 65, 65, 255) : IM_COL32(255, 175, 40, 255);
                                DrawTextShadow(dl, ImVec2(foot2D.x - kts.x * 0.5f, bMin.y - kts.y - 16.0f), kCol, killBuf);
                            }
                        }
                    }

                    if (g_Config.espNameAndDist) {
                        char labelBuf[64];
                        std::snprintf(labelBuf, sizeof(labelBuf), "%s [%.0fm]", nameBuf, dist);
                        const ImVec2 ts = ImGui::CalcTextSize(labelBuf);
                        DrawTextShadow(dl, ImVec2(foot2D.x - ts.x * 0.5f, br.y + 3.0f),
                                       ImGui::ColorConvertFloat4ToU32(g_Config.colText), labelBuf);
                    }
                }
            }
        }

        // 2. Minimap ESP (100% internal RectTransform bounds + auto Red-side flip)
        if (g_Config.minimapEnabled && hasMinimapRect && (!g_Config.minimapEnemyOnly || h.isEnemy)) {
            ImVec2 mPos = Math::MapToMinimap(
                h.pos,
                g_Config.worldMinX, g_Config.worldMaxX,
                g_Config.worldMinZ, g_Config.worldMaxZ,
                mmTL,
                mmSize,
                flipRed
            );
            // Slight per-hero offset when multiple dots stack on the same spot
            for (int j = 0; j < i; ++j) {
                const HeroSnapshot& prev = snap.heroes[j];
                if (g_Config.minimapEnemyOnly && !prev.isEnemy) continue;
                if (prev.pos.DistanceTo(h.pos) < 1.2f) {
                    const float ang = static_cast<float>((h.objId % 6) * 1.0472f);
                    mPos.x += std::cos(ang) * 4.0f;
                    mPos.y += std::sin(ang) * 4.0f;
                    break;
                }
            }
            const float r = g_Config.minimapDotRadius;
            dl->AddCircleFilled(mPos, r + 1.5f, IM_COL32(0, 0, 0, 220), 20);
            dl->AddCircleFilled(mPos, r, ImGui::ColorConvertFloat4ToU32(g_Config.colMinimapDot), 20);

            if (g_Config.minimapShowHpArc) {
                constexpr float kStart = -1.5707963f;
                const float kEnd = kStart + 6.2831853f * hpRatio;
                dl->PathClear();
                dl->PathArcTo(mPos, r + 2.5f, kStart, kEnd, 20);
                dl->PathStroke(HealthColor(hpRatio), 0, 2.0f);
            }

            if (g_Config.minimapShowShortName) {
                char shortBuf[8];
                std::snprintf(shortBuf, sizeof(shortBuf), "%d", h.objId);
                const ImVec2 ts = ImGui::CalcTextSize(shortBuf);
                DrawTextShadow(dl, ImVec2(mPos.x - ts.x * 0.5f, mPos.y + r + 2.0f),
                               IM_COL32(255, 255, 255, 240), shortBuf);
            }
        }
        if (g_Config.espEnabled && snap.hasMatrix && h.isEnemy) {
            const float dist = snap.hasLocal ? snap.localPos.DistanceTo(h.pos) : 0.0f;
            if (dist <= g_Config.espMaxDistance) {
                Math::Vector3 headPos = h.pos;
                headPos.y += 2.1f;
                ImVec2 f{}, hd{};
                if (!Math::WorldToScreen(h.pos, snap.vp, screenSize, f) ||
                    !Math::WorldToScreen(headPos, snap.vp, screenSize, hd)) {
                    ++snap.skipW2S;
                }
            }
        }
    }

    if (g_Config.espDebugHeroCount) {
        char dbgLine[160];
        std::snprintf(dbgLine, sizeof(dbgLine),
                      "HeroesFound=%d/10 | EnemyFound=%d/5 | Rendered=%d | Skip(Null=%d EDead=%d ADead=%d Pos=%d W2S=%d)",
                      snap.heroesFound, snap.enemyFound, snap.renderedEnemies,
                      snap.skipNull, snap.skipDead, snap.skipAllyDead, snap.skipPos, snap.skipW2S);
        const ImVec2 ts = ImGui::CalcTextSize(dbgLine);
        const ImVec2 dPos(20.0f, screenSize.y - ts.y - 18.0f);
        dl->AddRectFilled(ImVec2(dPos.x - 6.0f, dPos.y - 3.0f),
                          ImVec2(dPos.x + ts.x + 6.0f, dPos.y + ts.y + 3.0f),
                          IM_COL32(14, 16, 22, 200), 4.0f);
        DrawTextShadow(dl, dPos, IM_COL32(56, 189, 248, 255), dbgLine);
    }

    // 3. Minion & Jungle Monster HP Overlay + Kalista E Damage Indicator + Minimap Jungle Icons
    const float pulse = 0.5f + 0.5f * std::sin(static_cast<float>(ImGui::GetTime()) * 10.0f);
    for (int i = 0; i < snap.unitCount; ++i) {
        const UnitSnapshot& u = snap.units[i];
        const JungleMonsterInfo jInfo = u.isJungle ? GetJungleMonsterInfo(u.resId, u.isEpic) : JungleMonsterInfo{};

        // 3a. Minimap Blue / Red / Epic Monster Icons
        if (u.isJungle && g_Config.minimapEnabled && hasMinimapRect) {
            const bool isBlueRed = (jInfo.kind == JungleKind::Blue || jInfo.kind == JungleKind::Red);
            const bool isEpicKind = (jInfo.kind == JungleKind::Dragon || jInfo.kind == JungleKind::Baron || jInfo.kind == JungleKind::Herald);
            if ((isBlueRed && g_Config.minimapShowBlueRed) || (isEpicKind && g_Config.minimapShowEpicMonsters)) {
                const ImVec2 mPos = Math::MapToMinimap(
                    u.pos,
                    g_Config.worldMinX, g_Config.worldMaxX,
                    g_Config.worldMinZ, g_Config.worldMaxZ,
                    mmTL,
                    mmSize,
                    flipRed
                );
                const float r = isEpicKind ? 9.5f : 7.5f;
                const bool underAttack = (u.maxHp > 10.0f) && (u.hp < u.maxHp * 0.995f);

                if (underAttack) {
                    const int alpha = static_cast<int>(130.0f + 125.0f * pulse);
                    dl->AddCircle(mPos, r + 3.0f + 2.0f * pulse, IM_COL32(255, 220, 40, alpha), 24, 2.2f);
                }
                dl->AddCircleFilled(mPos, r + 1.4f, IM_COL32(0, 0, 0, 225), 24);
                dl->AddCircleFilled(mPos, r, jInfo.color, 24);
                dl->AddCircle(mPos, r, IM_COL32(255, 255, 255, 210), 24, 1.2f);

                const ImVec2 ts = ImGui::CalcTextSize(jInfo.shortTag);
                DrawTextShadow(dl, ImVec2(mPos.x - ts.x * 0.5f, mPos.y - ts.y * 0.5f),
                               IM_COL32(255, 255, 255, 255), jInfo.shortTag);
            }
        }

        // 3b. World HP Bar + Name + Kalista E Damage Indicator
        if (!snap.hasMatrix) continue;
        if (u.isJungle && !g_Config.showJungleHp) continue;
        if (!u.isJungle && !g_Config.showMinionHp) continue;

        const float dist = snap.hasLocal ? snap.localPos.DistanceTo(u.pos) : 0.0f;
        if (dist > g_Config.espMaxDistance) continue;

        Math::Vector3 headPos = u.pos;
        headPos.y += u.isEpic ? 2.4f : (u.isJungle ? 1.8f : 1.3f);

        ImVec2 head2D{};
        if (!Math::WorldToScreen(headPos, snap.vp, screenSize, head2D)) continue;

        const float barW = u.isEpic ? 76.0f : (u.isJungle ? 58.0f : 38.0f);
        const float barH = u.isEpic ? 7.5f : (u.isJungle ? 6.0f : 4.5f);
        const ImVec2 bMin(head2D.x - barW * 0.5f, head2D.y - barH);
        const ImVec2 bMax(head2D.x + barW * 0.5f, head2D.y);

        if (u.isJungle) {
            char nameStr[32];
            if (jInfo.known) {
                if (g_Config.espShowJungleResId) {
                    std::snprintf(nameStr, sizeof(nameStr), "%s[%d]", jInfo.name, u.resId);
                } else {
                    std::snprintf(nameStr, sizeof(nameStr), "%s", jInfo.name);
                }
            } else {
                std::snprintf(nameStr, sizeof(nameStr), "JNG#%d", u.resId);
            }

            const bool useNidJungle = u.isHunted && g_Config.nidaleeShowDamageBar && u.nidaleeDmg > 0.0f && u.spearStacks == 0;
            const float margin = std::clamp(g_Config.autoESafetyMargin, 50.0f, 130.0f) * 0.01f;
            const float finalDmg = u.rendDmg * margin;
            char labelBuf[64];
            if (u.isEpic && u.spearStacks > 0) {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s %.0f/%.0f(Cap)", nameStr, u.hp, finalDmg);
            } else {
                std::snprintf(labelBuf, sizeof(labelBuf), "%s %.0f", nameStr, u.hp);
            }

            const float barDmg = useNidJungle ? u.nidaleeDmg : u.rendDmg;
            const int barStk   = useNidJungle ? 1 : u.spearStacks;
            const bool showBar = useNidJungle || g_Config.showKalistaEDamageBar;
            DrawHpBarWithRend(dl, bMin, bMax, u.hp, u.maxHp, barDmg, barStk,
                              false, showBar, nullptr);

            const float nidMargin = std::clamp(g_Config.nidaleeSafetyMargin, 70.0f, 120.0f) * 0.01f;
            const bool nidKillable = useNidJungle && (u.nidaleeDmg * nidMargin >= u.hp);
            const ImVec2 ts = ImGui::CalcTextSize(labelBuf);
            const bool isKillable = (g_Config.showKalistaEDamageBar && (u.spearStacks > 0) && (finalDmg >= u.hp)) || nidKillable;
            const float labelY = isKillable ? (bMin.y - ts.y * 2.0f - 4.0f) : (bMin.y - ts.y - 2.0f);
            DrawTextShadow(dl, ImVec2(head2D.x - ts.x * 0.5f, labelY), jInfo.color, labelBuf);

            if (nidKillable) {
                char killBuf[40];
                const bool inRange = (u.edgeDist <= g_Config.nidaleeHuntedWRange);
                if (inRange) {
                    std::snprintf(killBuf, sizeof(killBuf), "KILL (IN RANGE)");
                } else {
                    std::snprintf(killBuf, sizeof(killBuf), "KILL (OUT RANGE: %.1fm)", u.edgeDist);
                }
                const ImVec2 kts = ImGui::CalcTextSize(killBuf);
                const ImU32 kCol = inRange ? IM_COL32(255, 65, 65, 255) : IM_COL32(255, 175, 40, 255);
                DrawTextShadow(dl, ImVec2(head2D.x - kts.x * 0.5f, labelY - kts.y - 2.0f), kCol, killBuf);
            }
        } else {
            DrawHpBarWithRend(dl, bMin, bMax, u.hp, u.maxHp, u.rendDmg, u.spearStacks,
                              true, g_Config.showKalistaEDamageBar, nullptr);
        }
    }
}

void DrawFpsCounter(ImDrawList* dl, ImVec2 screenSize) {
    if (!g_Config.showFpsCounter) return;
    static float s_SmoothDt = 1.0f / 60.0f;
    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.25f);
    s_SmoothDt += (dt - s_SmoothDt) * 0.12f;
    const float fps = 1.0f / std::max(0.001f, s_SmoothDt);
    const float ms  = s_SmoothDt * 1000.0f;

    char buf[48];
    std::snprintf(buf, sizeof(buf), "%.0f FPS | %.1f ms", fps, ms);
    const ImVec2 ts = ImGui::CalcTextSize(buf);
    const ImVec2 pos(screenSize.x - ts.x - 16.0f, 10.0f);
    dl->AddRectFilled(ImVec2(pos.x - 8.0f, pos.y - 4.0f),
                      ImVec2(pos.x + ts.x + 8.0f, pos.y + ts.y + 4.0f),
                      IM_COL32(14, 16, 22, 200), 6.0f);
    const ImU32 col = (fps >= 100.0f) ? IM_COL32(74, 222, 128, 255)
                    : (fps >= 55.0f)  ? IM_COL32(56, 189, 248, 255)
                                      : IM_COL32(251, 146, 60, 255);
    DrawTextShadow(dl, pos, col, buf);
}

void DrawNidaleeDebugOverlay(ImDrawList* dl, const FrameSnapshot& snap) {
    if (!g_Config.nidaleeDebugOverlay || !snap.nidalee.valid) return;
    const ImVec2 pos(20.0f, 440.0f);
    char lines[6][128];
    int n = 0;
    const auto& ns = snap.nidalee;
    const float curDist = NidaleeCombo::GetCurrentTargetDist();
    float wAimX = 0.0f, wAimZ = 0.0f;
    int32_t wTgtId = 0;
    NidaleeCombo::GetLastWAim(wAimX, wAimZ, wTgtId);
    NidaleeCombo::ComboDamageBreakdown dbgDmg{};
    float dbgTgtHp = 0.0f;
    NidaleeCombo::GetLastDamageDebug(dbgDmg, dbgTgtHp);
    std::snprintf(lines[n++], 128, "Form=%c | State=%s | StepDrop=%.0f | Dist=%.2fm",
                  ns.isCougarForm ? 'C' : 'H',
                  NidaleeCombo::GetComboStateName(),
                  NidaleeCombo::GetLastStepHpDrop(),
                  (curDist < 900.0f ? curDist : 0.0f));
    std::snprintf(lines[n++], 128, "W=%.0f E=%.0f Q=%.0f Proc=%.0f | Total=%.0f / HP=%.0f (MR=%.1f)",
                  dbgDmg.dmgW, dbgDmg.dmgE, dbgDmg.dmgQ, dbgDmg.dmgProc,
                  dbgDmg.total, dbgTgtHp, dbgDmg.effectiveMR);
    std::snprintf(lines[n++], 128, "W_Aim=(%.2f, %.2f) | Tgt=%d | W/E/Q=%d%d%d | Abort=%s",
                  wAimX, wAimZ, wTgtId,
                  ns.w.ready ? 1 : 0, ns.e.ready ? 1 : 0, ns.q.ready ? 1 : 0,
                  NidaleeCombo::GetLastAbortReason());
    for (int i = 0; i < snap.heroCount && n < 6; ++i) {
        if (!snap.heroes[i].isEnemy) continue;
        std::snprintf(lines[n++], 128, "Enemy#%d HP=%.0f Hunted=%d ComboDmg=%.0f %s",
                      snap.heroes[i].objId, snap.heroes[i].hp, snap.heroes[i].isHunted ? 1 : 0,
                      snap.heroes[i].nidaleeDmg,
                      (snap.heroes[i].isHunted && snap.heroes[i].nidaleeDmg >= snap.heroes[i].hp) ? "[KILL]" : "");
    }
    float maxW = 260.0f;
    const float lineH = ImGui::GetTextLineHeightWithSpacing();
    for (int i = 0; i < n; ++i) maxW = std::max(maxW, ImGui::CalcTextSize(lines[i]).x);
    dl->AddRectFilled(ImVec2(pos.x - 8.0f, pos.y - 6.0f),
                      ImVec2(pos.x + maxW + 10.0f, pos.y + n * lineH + 6.0f),
                      IM_COL32(14, 16, 22, 220), 6.0f);
    dl->AddRect(ImVec2(pos.x - 8.0f, pos.y - 6.0f),
                ImVec2(pos.x + maxW + 10.0f, pos.y + n * lineH + 6.0f),
                IM_COL32(168, 85, 247, 180), 6.0f);
    for (int i = 0; i < n; ++i) {
        DrawTextShadow(dl, ImVec2(pos.x, pos.y + i * lineH), IM_COL32(235, 240, 248, 255), lines[i]);
    }
}

} // namespace ESP
