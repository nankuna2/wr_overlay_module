#include "NidaleeCombo.h"
#include "KalistaAutoE.h"
#include "Offsets.h"
#include "Config.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>

namespace NidaleeCombo {

namespace {

using Clock = std::chrono::steady_clock;

uintptr_t s_Il2CppBase = 0;
std::atomic<int> s_State{static_cast<int>(ComboState::Idle)};
std::atomic<uintptr_t> s_TargetActor{0};
std::atomic<uintptr_t> s_LocalActor{0};
std::atomic<int32_t> s_TargetId{0};
std::atomic<float> s_TargetX{0.0f};
std::atomic<float> s_TargetY{0.0f};
std::atomic<float> s_TargetZ{0.0f};
std::atomic<float> s_TargetHp{0.0f};
std::atomic<float> s_TargetDist{0.0f};
std::atomic<float> s_LocalX{0.0f};
std::atomic<float> s_LocalY{0.0f};
std::atomic<float> s_LocalZ{0.0f};
std::atomic<float> s_LastWAimX{0.0f};
std::atomic<float> s_LastWAimZ{0.0f};
std::atomic<bool>  s_CougarNow{false};
std::atomic<bool>  s_UsedRInCombo{false};
std::atomic<float> s_HpBeforeStep{0.0f};
std::atomic<float> s_StepDrop{0.0f};
std::atomic<const char*> s_AbortReason{"None"};

std::mutex s_VpMutex;
Math::Matrix4x4 s_VP{};
float s_ScreenW = 0.0f;
float s_ScreenH = 0.0f;
bool s_HasVP = false;
ComboDamageBreakdown s_LastDbgDmg{};
float s_LastDbgTargetHp = 0.0f;

Clock::time_point s_ComboStart{};
Clock::time_point s_StepTime{};
Clock::time_point s_LastRCastTime{};
Clock::time_point s_StepCastTime{};
int32_t s_FirstHumanQResId = 0;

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

int64_t ElapsedMs(Clock::time_point since) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - since).count();
}

bool CheckSlotReady(uintptr_t slot, float curMp, int& outLv, int32_t& outMainId, int32_t& outResId, float& outRange) {
    outLv = ReadMem<int32_t>(slot + Offsets::Skill::SlotLevel);
    outMainId = ReadMem<int32_t>(slot + Offsets::Skill::SlotMainId);
    outResId = 0;
    outRange = 0.0f;

    const uintptr_t skill = ReadMem<uintptr_t>(slot + Offsets::Skill::SlotCurrentSkill);
    if (!IsValidPtr(skill)) return false;

    outResId = ReadMem<int32_t>(skill + Offsets::Skill::SkillResId);
    outRange = static_cast<float>(ReadMem<int64_t>(skill + Offsets::Skill::SkillCurRange)) / 16384.0f;
    if (outLv <= 0) return false;

    const int64_t joyCdRaw = ReadMem<int64_t>(slot + Offsets::Skill::SlotJoystickCd);
    if (joyCdRaw > 0) return false;

    const bool canCast = ReadMem<uint8_t>(skill + Offsets::Skill::SkillCanBeCast) != 0;
    const float cost = static_cast<float>(ReadMem<int64_t>(skill + Offsets::Skill::SkillConsumeNum)) / 16384.0f;
    const uintptr_t cdNode = ReadMem<uintptr_t>(skill + Offsets::Skill::SkillCdTrigger + Offsets::Skill::CdTriggerNode);
    const bool onCd = IsValidPtr(cdNode) ? (ReadMem<uint8_t>(cdNode + Offsets::Skill::CdNodeIsOnCd) != 0) : false;
    return canCast && !onCd && (curMp >= cost);
}

void AbortToIdle(const char* reason) {
    s_State.store(static_cast<int>(ComboState::Idle), std::memory_order_release);
    s_TargetActor.store(0, std::memory_order_release);
    s_UsedRInCombo.store(false, std::memory_order_relaxed);
    if (reason) s_AbortReason.store(reason, std::memory_order_relaxed);
}

void AbortToCooldown(const char* reason) {
    s_TargetActor.store(0, std::memory_order_release);
    s_UsedRInCombo.store(false, std::memory_order_relaxed);
    s_StepTime = Clock::now();
    if (reason) s_AbortReason.store(reason, std::memory_order_relaxed);
    s_State.store(static_cast<int>(ComboState::Cooldown), std::memory_order_release);
}

} // namespace

void Init(uintptr_t il2cppBase) {
    s_Il2CppBase = il2cppBase;
    s_FirstHumanQResId = 0;
    s_LastRCastTime = Clock::now() - std::chrono::seconds(10);
    s_StepDrop.store(0.0f, std::memory_order_relaxed);
    AbortToIdle("None");
}

ComboState GetState() {
    return static_cast<ComboState>(s_State.load(std::memory_order_acquire));
}

const char* GetComboStateName() {
    switch (GetState()) {
        case ComboState::Idle:        return "IDLE";
        case ComboState::WaitCougar:  return "WAIT_COUGAR";
        case ComboState::CastW:       return "CAST_W";
        case ComboState::WaitWDamage: return "WAIT_W_DMG";
        case ComboState::CastE:       return "CAST_E";
        case ComboState::WaitQ:       return "WAIT_Q";
        case ComboState::CastQ:       return "CAST_Q";
        case ComboState::CastAA:      return "CAST_AA";
        case ComboState::Cooldown:    return "COOLDOWN";
        default:                      return "IDLE";
    }
}

const char* GetLastAbortReason() {
    return s_AbortReason.load(std::memory_order_relaxed);
}

float GetCurrentTargetDist() {
    return s_TargetDist.load(std::memory_order_relaxed);
}

float GetLastStepHpDrop() {
    return s_StepDrop.load(std::memory_order_relaxed);
}

void GetLastWAim(float& outDirX, float& outDirZ, int32_t& outTargetId) {
    outDirX = s_LastWAimX.load(std::memory_order_relaxed);
    outDirZ = s_LastWAimZ.load(std::memory_order_relaxed);
    outTargetId = s_TargetId.load(std::memory_order_relaxed);
}

void SetViewProj(const Math::Matrix4x4& vp, float screenW, float screenH) {
    std::lock_guard<std::mutex> lock(s_VpMutex);
    s_VP = vp;
    s_ScreenW = screenW;
    s_ScreenH = screenH;
    s_HasVP = vp.IsFinite() && screenW > 10.0f && screenH > 10.0f;
}

void GetLastDamageDebug(ComboDamageBreakdown& outDmg, float& outTargetHp) {
    std::lock_guard<std::mutex> lock(s_VpMutex);
    outDmg = s_LastDbgDmg;
    outTargetHp = s_LastDbgTargetHp;
}

float ReadBoundingRadius(uintptr_t attrPtr) {
    if (!IsValidPtr(attrPtr)) return 0.65f;
    const int64_t raw = ReadMem<int64_t>(attrPtr + Offsets::Attr::BoundingRadius);
    const float r = static_cast<float>(raw) / 16384.0f;
    return (std::isfinite(r) && r > 0.1f && r < 5.0f) ? r : 0.65f;
}

float CalcEdgeDistanceXZ(const Math::Vector3& a, float radA, const Math::Vector3& b, float radB) {
    const float dist2D = std::hypot(b.x - a.x, b.z - a.z);
    return std::max(0.0f, dist2D - radA - radB);
}

void ApplyFrameRateOnGameThread() {
#if defined(__aarch64__)
    if (!IsValidPtr(s_Il2CppBase)) return;
    static bool s_LastUnlock = false;
    static int s_LastFps = -1;
    if (s_LastUnlock == g_Config.unlock120Hz && s_LastFps == g_Config.targetFps) return;
    s_LastUnlock = g_Config.unlock120Hz;
    s_LastFps = g_Config.targetFps;

    using FnSetInt = void (*)(int32_t);
    auto fnSetFps   = reinterpret_cast<FnSetInt>(s_Il2CppBase + Offsets::Perf::SetTargetFrameRateRVA);
    auto fnSetVSync = reinterpret_cast<FnSetInt>(s_Il2CppBase + Offsets::Perf::SetVSyncCountRVA);
    if (g_Config.unlock120Hz) {
        fnSetVSync(0);
        fnSetFps(std::clamp(g_Config.targetFps, 60, 120));
    } else {
        fnSetVSync(1);
        fnSetFps(60);
    }
#endif
}

bool HasHuntedBuff(uintptr_t actorPtr) {
    if (!IsValidPtr(actorPtr)) return false;
    const uintptr_t buffMgr = ReadMem<uintptr_t>(actorPtr + Offsets::Hero::BuffMgrPtr);
    if (!IsValidPtr(buffMgr)) return false;

    const uintptr_t vecBegin = ReadMem<uintptr_t>(buffMgr + Offsets::Buff::BuffsVecBegin);
    const uintptr_t vecEnd   = ReadMem<uintptr_t>(buffMgr + Offsets::Buff::BuffsVecEnd);
    if (!IsValidPtr(vecBegin) || !IsValidPtr(vecEnd) || vecEnd <= vecBegin) return false;

    const int rawCount = static_cast<int>((vecEnd - vecBegin) / sizeof(uintptr_t));
    if (rawCount <= 0 || rawCount > 256) return false;
    const int count = std::min(rawCount, 128);

    const int32_t champNum = (s_FirstHumanQResId > 1000000) ? ((s_FirstHumanQResId / 10000) % 1000) : 76;
    const int32_t autoBuffPrefix = 3000 + champNum;

    for (int i = 0; i < count; ++i) {
        const uintptr_t buff = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(i) * sizeof(uintptr_t));
        if (!IsValidPtr(buff)) continue;
        const int32_t resId = ReadMem<int32_t>(buff + Offsets::Buff::ResId);
        if (g_Config.nidaleeHuntedBuffId != 0) {
            if (resId == g_Config.nidaleeHuntedBuffId) return true;
        } else {
            if ((resId / 10000) == autoBuffPrefix) return true;
        }
    }
    return false;
}

LocalNidaleeState QueryLocalState() {
    LocalNidaleeState st{};
    if (!IsValidPtr(s_Il2CppBase)) return st;

    const uintptr_t fevisiKlass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::EntityManager::FEVisiTypeInfo);
    const uintptr_t fevisiStat  = IsValidPtr(fevisiKlass) ? ReadMem<uintptr_t>(fevisiKlass + Offsets::EntityManager::KlassStaticFields) : 0;
    const uintptr_t myHeroVisi  = IsValidPtr(fevisiStat) ? ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::MyHeroVisi) : 0;
    const uintptr_t myActorMgd  = IsValidPtr(myHeroVisi) ? ReadMem<uintptr_t>(myHeroVisi + Offsets::EntityManager::ActorVisiToActor) : 0;
    const uintptr_t localPtr    = IsValidPtr(myActorMgd) ? ReadMem<uintptr_t>(myActorMgd + Offsets::EntityManager::ManagedNativeInst) : 0;
    if (!IsValidPtr(localPtr)) return st;

    st.valid = true;
    st.localActor = localPtr;
    st.heroVtable = ReadMem<uintptr_t>(localPtr + Offsets::Hero::VTable);

    const uintptr_t trans = ReadMem<uintptr_t>(localPtr + Offsets::Hero::TransformPtr);
    if (IsValidPtr(trans)) {
        st.pos = {
            ReadMem<int32_t>(trans + Offsets::Hero::TransPosX) / 16384.0f,
            ReadMem<int32_t>(trans + Offsets::Hero::TransPosY) / 16384.0f,
            ReadMem<int32_t>(trans + Offsets::Hero::TransPosZ) / 16384.0f
        };
    }

    const uintptr_t attr = ReadMem<uintptr_t>(localPtr + Offsets::Hero::AttrPtr);
    if (IsValidPtr(attr)) {
        const float curHp = static_cast<float>(ReadMem<int64_t>(attr + Offsets::Attr::CurHpFix64)) / 16384.0f;
        st.alive           = !KalistaAutoE::IsActorDead(attr, curHp);
        st.boundingRadius  = ReadBoundingRadius(attr);
        st.ad              = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrAttack, 0.0f);
        st.ap              = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMagic, 0.0f);
        st.mp              = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMp, 0.0f);
        st.magicPenFlat    = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMagicPierce, 0.0f);
        st.magicPenPercent = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMagicPierceRate, 0.0f);
    }

    const uintptr_t skillMgr = ReadMem<uintptr_t>(localPtr + Offsets::Hero::SkillMgrPtr);
    if (IsValidPtr(skillMgr)) {
        const uintptr_t vecBegin = ReadMem<uintptr_t>(skillMgr + Offsets::Skill::SlotsVecBegin);
        const uintptr_t vecEnd   = ReadMem<uintptr_t>(skillMgr + Offsets::Skill::SlotsVecEnd);
        if (IsValidPtr(vecBegin) && IsValidPtr(vecEnd) && vecEnd > vecBegin) {
            const int count = std::min(static_cast<int>((vecEnd - vecBegin) / sizeof(uintptr_t)), 24);
            for (int i = 0; i < count; ++i) {
                const uintptr_t slot = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(i) * sizeof(uintptr_t));
                if (!IsValidPtr(slot)) continue;
                const int32_t idx = ReadMem<int32_t>(slot + Offsets::Skill::SlotIndex);
                if (idx == Offsets::Skill::kSlotIndexAA) {
                    int aaLv = 0;
                    int32_t aaMain = 0, aaRes = 0;
                    CheckSlotReady(slot, st.mp, aaLv, aaMain, aaRes, st.attackRange);
                } else if (idx == Offsets::Skill::kSlotIndexQ) {
                    st.q.ready = CheckSlotReady(slot, st.mp, st.q.level, st.q.mainId, st.q.resId, st.q.range);
                } else if (idx == Offsets::Skill::kSlotIndexW) {
                    st.w.ready = CheckSlotReady(slot, st.mp, st.w.level, st.w.mainId, st.w.resId, st.w.range);
                } else if (idx == Offsets::Skill::kSlotIndexE) {
                    st.e.ready = CheckSlotReady(slot, st.mp, st.e.level, st.e.mainId, st.e.resId, st.e.range);
                } else if (idx == Offsets::Skill::kSlotIndexR) {
                    st.r.ready = CheckSlotReady(slot, st.mp, st.r.level, st.r.mainId, st.r.resId, st.r.range);
                }
            }
        }
    }

    if (st.attackRange >= 3.0f && st.q.resId != 0 && s_FirstHumanQResId == 0) {
        s_FirstHumanQResId = st.q.resId;
    }

    // Reliable Cougar detection:
    // 1. Explicit Cougar Q SkillResId override
    // 2. AttackRange (< 3.0m = Cougar melee, >= 3.0m = Human 5.25m)
    // 3. Fallback Q SkillResId delta from verified Human Q
    if (g_Config.nidaleeCougarQSkillId != 0) {
        st.isCougarForm = (st.q.resId == g_Config.nidaleeCougarQSkillId) || (st.q.mainId == g_Config.nidaleeCougarQSkillId);
    } else if (st.attackRange > 0.5f) {
        st.isCougarForm = (st.attackRange < 3.0f);
    } else if (s_FirstHumanQResId != 0 && st.q.resId != 0) {
        st.isCougarForm = (st.q.resId != s_FirstHumanQResId);
    }
    return st;
}

ComboDamageBreakdown ComputeComboDamage(
    int rLevel,
    float ap,
    float ad,
    float mPenFlat,
    float mPenPct,
    float targetHp,
    float targetMaxHp,
    float targetMR,
    bool isHunted
) {
    ComboDamageBreakdown out{};
    const int idx = std::clamp(rLevel - 1, 0, 3);

    float penPct = (mPenPct > 1.0f) ? (mPenPct * 0.01f) : mPenPct;
    penPct = std::clamp(penPct, 0.0f, 1.0f);
    out.effectiveMR = std::max(0.0f, targetMR * (1.0f - penPct) - std::max(0.0f, mPenFlat));
    const float mrMult = 100.0f / (100.0f + out.effectiveMR);

    const float baseAD = std::min(ad, 58.0f + 14.0f * static_cast<float>(idx));
    const float bonusAD = std::max(0.0f, ad - baseAD);

    out.dmgW = (g_Config.nidaleeWBase[idx] + ap * g_Config.nidaleeWRatioAP) * mrMult;
    out.dmgE = (g_Config.nidaleeEBase[idx] + bonusAD * g_Config.nidaleeERatioBonusAD + ap * g_Config.nidaleeERatioAP) * mrMult;

    const float hpAfterWE = std::max(0.0f, targetHp - out.dmgW - out.dmgE);
    const float missingHpPct = std::clamp((targetMaxHp - hpAfterWE) / std::max(1.0f, targetMaxHp), 0.0f, 1.0f);
    const float rawQ = (g_Config.nidaleeQBase[idx] + ad * g_Config.nidaleeQRatioAD + ap * g_Config.nidaleeQRatioAP) *
                       (1.0f + missingHpPct * g_Config.nidaleeQMissingHpMult) *
                       (isHunted ? g_Config.nidaleeQHuntedMult : 1.0f);
    out.dmgQ = rawQ * mrMult;

    if (g_Config.nidaleeSpellbladeMode == 1) {
        out.dmgProc = baseAD * mrMult;
    } else if (g_Config.nidaleeSpellbladeMode == 2) {
        out.dmgProc = (0.75f * baseAD + 0.50f * ap) * mrMult;
    }

    const float margin = std::clamp(g_Config.nidaleeSafetyMargin, 70.0f, 120.0f) * 0.01f;
    out.total = (out.dmgW + out.dmgE + out.dmgQ + out.dmgProc) * margin;
    return out;
}

void Update() {
    if (!g_Config.nidaleeAutoCombo) {
        if (GetState() != ComboState::Idle) AbortToIdle("Disabled");
        return;
    }

    const LocalNidaleeState st = QueryLocalState();
    s_CougarNow.store(st.isCougarForm, std::memory_order_relaxed);

    if (!st.valid || !st.alive) {
        if (GetState() != ComboState::Idle) AbortToIdle("LocalDead");
        return;
    }

    s_LocalActor.store(st.localActor, std::memory_order_relaxed);
    s_LocalX.store(st.pos.x, std::memory_order_relaxed);
    s_LocalY.store(st.pos.y, std::memory_order_relaxed);
    s_LocalZ.store(st.pos.z, std::memory_order_relaxed);

    const ComboState curState = GetState();
    if (curState == ComboState::Cooldown) {
        if (ElapsedMs(s_StepTime) >= 200) {
            AbortToIdle(GetLastAbortReason());
        }
        return;
    }

    if (curState != ComboState::Idle) {
        // Hard 1.8s total combo timeout
        if (ElapsedMs(s_ComboStart) > 1800) {
            AbortToCooldown("Timeout");
            return;
        }
        const uintptr_t tgt = s_TargetActor.load(std::memory_order_acquire);
        const uintptr_t attr = IsValidPtr(tgt) ? ReadMem<uintptr_t>(tgt + Offsets::Hero::AttrPtr) : 0;
        const float hp = IsValidPtr(attr)
            ? (static_cast<float>(ReadMem<int64_t>(attr + Offsets::Attr::CurHpFix64)) / 16384.0f)
            : 0.0f;
        if (!IsValidPtr(attr) || KalistaAutoE::IsActorDead(attr, hp)) {
            AbortToCooldown("TargetDead");
            return;
        }
        s_TargetHp.store(hp, std::memory_order_relaxed);
        const float hpBefore = s_HpBeforeStep.load(std::memory_order_relaxed);
        s_StepDrop.store(std::max(0.0f, hpBefore - hp), std::memory_order_relaxed);

        const uintptr_t trans = ReadMem<uintptr_t>(tgt + Offsets::Hero::TransformPtr);
        if (IsValidPtr(trans)) {
            const Math::Vector3 tPos{
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosX) / 16384.0f,
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosY) / 16384.0f,
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosZ) / 16384.0f
            };
            if (tPos.IsFinite()) {
                s_TargetX.store(tPos.x, std::memory_order_relaxed);
                s_TargetY.store(tPos.y, std::memory_order_relaxed);
                s_TargetZ.store(tPos.z, std::memory_order_relaxed);
                s_TargetDist.store(CalcEdgeDistanceXZ(st.pos, st.boundingRadius, tPos, ReadBoundingRadius(attr)), std::memory_order_relaxed);
            }
        }

        // Strict W-hit confirmation, then instant E -> Q -> AA
        const int64_t stepElapsed = ElapsedMs(s_StepCastTime);
        const float curDist = s_TargetDist.load(std::memory_order_relaxed);

        if (curState == ComboState::WaitCougar) {
            if (st.isCougarForm && st.w.ready && ElapsedMs(s_StepTime) >= static_cast<int64_t>(g_Config.nidaleeDelayRW)) {
                s_State.store(static_cast<int>(ComboState::CastW), std::memory_order_release);
            } else if (!st.isCougarForm && ElapsedMs(s_ComboStart) > 900) {
                AbortToCooldown("R_Timeout");
            }
        } else if (curState == ComboState::WaitWDamage) {
            const bool wCastConfirmed = (!st.w.ready) || (stepElapsed >= 15);
            const bool primaryHit = wCastConfirmed &&
                                    (curDist <= g_Config.nidaleeERange) &&
                                    (hp < hpBefore - 1.0f);
            const bool shieldFallback = (!st.w.ready) &&
                                        (curDist <= 2.5f) &&
                                        (stepElapsed >= static_cast<int64_t>(g_Config.nidaleeWFallbackDelayMs));
            if (primaryHit || shieldFallback) {
                s_StepTime = Clock::now();
                s_State.store(static_cast<int>(ComboState::CastE), std::memory_order_release);
            } else if (stepElapsed > 700 && curDist > g_Config.nidaleeERange) {
                AbortToCooldown("W_Miss");
            }
        } else if (curState == ComboState::WaitQ) {
            if (ElapsedMs(s_StepTime) >= static_cast<int64_t>(g_Config.nidaleeDelayEQ)) {
                s_State.store(static_cast<int>(ComboState::CastQ), std::memory_order_release);
            }
        }
        return;
    }

    // Idle: check readiness (Cougar needs W+E+Q; Human needs R ready and 1500ms R lock)
    if (st.isCougarForm) {
        if (!st.w.ready || !st.e.ready || !st.q.ready) return;
    } else {
        if (!st.r.ready || ElapsedMs(s_LastRCastTime) < 1500) return;
    }

    const uintptr_t fevisiKlass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::EntityManager::FEVisiTypeInfo);
    const uintptr_t fevisiStat  = IsValidPtr(fevisiKlass) ? ReadMem<uintptr_t>(fevisiKlass + Offsets::EntityManager::KlassStaticFields) : 0;
    if (!IsValidPtr(fevisiStat)) return;

    uintptr_t bestTarget = 0;
    Math::Vector3 bestPos{};
    float bestEdgeDist = 9999.0f;
    int bestPriority = -1; // 2: Champion, 1: Epic/Buff, 0: Normal Jungle

    auto scanTeam = [&](uintptr_t teamPtr, bool isNeutral) {
        if (!IsValidPtr(teamPtr)) return;
        const uintptr_t members = ReadMem<uintptr_t>(teamPtr + Offsets::EntityManager::TeamMembers);
        const uintptr_t listObj = IsValidPtr(members) ? ReadMem<uintptr_t>(members + Offsets::EntityManager::ShellListInnerList) : 0;
        const uintptr_t vec     = IsValidPtr(listObj) ? ReadMem<uintptr_t>(listObj + Offsets::EntityManager::ShellListVector) : 0;
        if (!IsValidPtr(vec)) return;

        const uintptr_t vecBegin = ReadMem<uintptr_t>(vec);
        const uintptr_t vecEnd   = ReadMem<uintptr_t>(vec + sizeof(uintptr_t));
        if (!IsValidPtr(vecBegin) || !IsValidPtr(vecEnd) || vecEnd <= vecBegin) return;

        const int count = std::min(static_cast<int>((vecEnd - vecBegin) / sizeof(uintptr_t)), 96);
        for (int i = 0; i < count; ++i) {
            const uintptr_t actor = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(i) * sizeof(uintptr_t));
            if (!IsValidPtr(actor) || actor == st.localActor) continue;

            const bool isHero = (ReadMem<uintptr_t>(actor + Offsets::Hero::VTable) == st.heroVtable);
            if (!isNeutral && !isHero) continue; // Only enemy champions on EnemyTeam
            if (!isNeutral && !g_Config.nidaleeAutoChampions) continue;
            if (isNeutral && !g_Config.nidaleeAutoJungle) continue;

            const uintptr_t attr = ReadMem<uintptr_t>(actor + Offsets::Hero::AttrPtr);
            if (!IsValidPtr(attr)) continue;
            if (isNeutral && (ReadMem<uint8_t>(attr + Offsets::Attr::MonsterByte) & 0x3u) == 0u) continue;

            const float curHp = static_cast<float>(ReadMem<int64_t>(attr + Offsets::Attr::CurHpFix64)) / 16384.0f;
            if (KalistaAutoE::IsActorDead(attr, curHp)) continue;

            const uintptr_t trans = ReadMem<uintptr_t>(actor + Offsets::Hero::TransformPtr);
            if (!IsValidPtr(trans)) continue;
            const Math::Vector3 tPos{
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosX) / 16384.0f,
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosY) / 16384.0f,
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosZ) / 16384.0f
            };
            if (!tPos.IsFinite()) continue;

            const float edgeDist = CalcEdgeDistanceXZ(st.pos, st.boundingRadius, tPos, ReadBoundingRadius(attr));
            if (edgeDist > g_Config.nidaleeHuntedWRange) continue;
            if (!HasHuntedBuff(actor)) continue;

            const float maxHp = std::max(curHp, KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMaxHp, curHp));
            const float mr    = KalistaAutoE::ReadAttrValue(attr, Offsets::Attr::kAttrMagicDef, 30.0f);
            const ComboDamageBreakdown dmg = ComputeComboDamage(
                std::max(1, st.r.level), st.ap, st.ad, st.magicPenFlat, st.magicPenPercent,
                curHp, maxHp, mr, true
            );
            {
                std::lock_guard<std::mutex> lock(s_VpMutex);
                s_LastDbgDmg = dmg;
                s_LastDbgTargetHp = curHp;
            }
            if (dmg.total < curHp) continue;

            int prio = 0;
            if (!isNeutral) {
                prio = 2;
            } else {
                const int32_t rid = ReadMem<int32_t>(actor + Offsets::Hero::ResId);
                const bool isEpicOrBuff = KalistaAutoE::IsEpicMonsterAttr(attr) || (rid == 201401) || (rid == 201402);
                prio = isEpicOrBuff ? 1 : 0;
            }

            if (prio > bestPriority || (prio == bestPriority && edgeDist < bestEdgeDist)) {
                bestPriority = prio;
                bestEdgeDist = edgeDist;
                bestTarget = actor;
                bestPos = tPos;
            }
        }
    };

    scanTeam(ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::EnemyTeam), false);
    scanTeam(ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::NeutralTeam), true);

    if (IsValidPtr(bestTarget)) {
        const uintptr_t bAttr = ReadMem<uintptr_t>(bestTarget + Offsets::Hero::AttrPtr);
        const float bHp = IsValidPtr(bAttr)
            ? (static_cast<float>(ReadMem<int64_t>(bAttr + Offsets::Attr::CurHpFix64)) / 16384.0f)
            : 0.0f;
        s_TargetActor.store(bestTarget, std::memory_order_release);
        s_TargetId.store(ReadMem<int32_t>(bestTarget + Offsets::Hero::HeroId), std::memory_order_relaxed);
        s_TargetX.store(bestPos.x, std::memory_order_relaxed);
        s_TargetY.store(bestPos.y, std::memory_order_relaxed);
        s_TargetZ.store(bestPos.z, std::memory_order_relaxed);
        s_TargetHp.store(bHp, std::memory_order_relaxed);
        s_HpBeforeStep.store(bHp, std::memory_order_relaxed);
        s_StepDrop.store(0.0f, std::memory_order_relaxed);
        s_TargetDist.store(bestEdgeDist, std::memory_order_relaxed);
        s_UsedRInCombo.store(false, std::memory_order_relaxed);
        s_AbortReason.store("None", std::memory_order_relaxed);
        s_ComboStart = Clock::now();
        s_StepTime   = s_ComboStart;
        s_StepCastTime = s_ComboStart;

        if (st.isCougarForm) {
            s_State.store(static_cast<int>(ComboState::CastW), std::memory_order_release);
        } else {
            // Will cast R once in OnSkillUIUpdate -> WaitCougar
            s_State.store(static_cast<int>(ComboState::WaitCougar), std::memory_order_release);
        }
    }
}

void OnSkillUIUpdate(uintptr_t skillUILogicThis) {
#if defined(__aarch64__)
    if (!IsValidPtr(skillUILogicThis) || !IsValidPtr(s_Il2CppBase)) return;
    const ComboState state = GetState();
    if (state == ComboState::Idle || state == ComboState::WaitWDamage ||
        state == ComboState::WaitQ || state == ComboState::Cooldown) {
        return;
    }

    int expectedSlot = -1;
    ComboState nextState = ComboState::Cooldown;
    if (state == ComboState::WaitCougar) {
        // Non-reentrant R lock: at most 1 R per combo, and never if already Cougar or within 1500ms
        if (s_CougarNow.load(std::memory_order_relaxed) ||
            s_UsedRInCombo.load(std::memory_order_relaxed) ||
            ElapsedMs(s_LastRCastTime) < 1500) {
            return;
        }
        expectedSlot = Offsets::Skill::kSlotIndexR;
        nextState = ComboState::WaitCougar;
    } else if (state == ComboState::CastW) {
        expectedSlot = Offsets::Skill::kSlotIndexW;
        nextState = ComboState::WaitWDamage;
    } else if (state == ComboState::CastE) {
        expectedSlot = Offsets::Skill::kSlotIndexE;
        nextState = (g_Config.nidaleeDelayEQ <= 1.0f) ? ComboState::CastQ : ComboState::WaitQ;
    } else if (state == ComboState::CastQ) {
        expectedSlot = Offsets::Skill::kSlotIndexQ;
        nextState = ComboState::CastAA;
    } else if (state == ComboState::CastAA) {
        expectedSlot = Offsets::Skill::kSlotIndexAA;
        nextState = ComboState::Cooldown;
    } else {
        return;
    }

    const int32_t slotIdx = ReadMem<int32_t>(skillUILogicThis + Offsets::SkillUI::LogicSlotIndex);
    if (slotIdx != expectedSlot) return;

    auto snapshotTargetHp = [&]() {
        const uintptr_t tgtPtr = s_TargetActor.load(std::memory_order_acquire);
        const uintptr_t attr = IsValidPtr(tgtPtr) ? ReadMem<uintptr_t>(tgtPtr + Offsets::Hero::AttrPtr) : 0;
        const float curHp = IsValidPtr(attr)
            ? (static_cast<float>(ReadMem<int64_t>(attr + Offsets::Attr::CurHpFix64)) / 16384.0f)
            : s_TargetHp.load(std::memory_order_relaxed);
        s_HpBeforeStep.store(curHp, std::memory_order_relaxed);
        s_StepDrop.store(0.0f, std::memory_order_relaxed);
        s_StepCastTime = Clock::now();
    };

    if (state == ComboState::WaitCougar) {
        s_UsedRInCombo.store(true, std::memory_order_release);
        s_LastRCastTime = Clock::now();
    } else if (state == ComboState::CastW) {
        snapshotTargetHp();
    }

    auto writeAimDir = [&]() {
        if (state != ComboState::CastW && state != ComboState::CastE) return;
        float lx = s_LocalX.load(std::memory_order_relaxed);
        float ly = s_LocalY.load(std::memory_order_relaxed);
        float lz = s_LocalZ.load(std::memory_order_relaxed);
        float tx = s_TargetX.load(std::memory_order_relaxed);
        float ty = s_TargetY.load(std::memory_order_relaxed);
        float tz = s_TargetZ.load(std::memory_order_relaxed);

        const uintptr_t localPtr = s_LocalActor.load(std::memory_order_relaxed);
        const uintptr_t tgtPtr   = s_TargetActor.load(std::memory_order_acquire);
        if (IsValidPtr(localPtr)) {
            const uintptr_t lTrans = ReadMem<uintptr_t>(localPtr + Offsets::Hero::TransformPtr);
            if (IsValidPtr(lTrans)) {
                lx = ReadMem<int32_t>(lTrans + Offsets::Hero::TransPosX) / 16384.0f;
                ly = ReadMem<int32_t>(lTrans + Offsets::Hero::TransPosY) / 16384.0f;
                lz = ReadMem<int32_t>(lTrans + Offsets::Hero::TransPosZ) / 16384.0f;
            }
        }
        if (IsValidPtr(tgtPtr)) {
            const uintptr_t tTrans = ReadMem<uintptr_t>(tgtPtr + Offsets::Hero::TransformPtr);
            if (IsValidPtr(tTrans)) {
                tx = ReadMem<int32_t>(tTrans + Offsets::Hero::TransPosX) / 16384.0f;
                ty = ReadMem<int32_t>(tTrans + Offsets::Hero::TransPosY) / 16384.0f;
                tz = ReadMem<int32_t>(tTrans + Offsets::Hero::TransPosZ) / 16384.0f;
            }
        }

        const float dx = tx - lx;
        const float dz = tz - lz;
        const float len = std::hypot(dx, dz);
        if (len <= 0.001f) return;

        const float dirX = dx / len;
        const float dirZ = dz / len;
        if (state == ComboState::CastW) {
            s_LastWAimX.store(dirX, std::memory_order_relaxed);
            s_LastWAimZ.store(dirZ, std::memory_order_relaxed);
        }

        // 1. Write SkillUILogic.watchForward (+0xD8), watchStrength (+0xE4), watchIsCancel (+0xEC)
        const Math::Vector3 worldDir{ dirX, 0.0f, dirZ };
        const float strength = 1.0f;
        const uint8_t cancel = 0;
        std::memcpy(reinterpret_cast<void*>(skillUILogicThis + Offsets::SkillUI::WatchForward), &worldDir, sizeof(worldDir));
        std::memcpy(reinterpret_cast<void*>(skillUILogicThis + Offsets::SkillUI::WatchStrength), &strength, sizeof(strength));
        std::memcpy(reinterpret_cast<void*>(skillUILogicThis + Offsets::SkillUI::WatchIsCancel), &cancel, sizeof(cancel));

        // 2. Write SkillUILogic.joysInfomation (+0x60) so OnSkillJoystickUp treats it as a MANUAL DRAG (never Tap/MoveDir!)
        float joyX = dirX;
        float joyY = dirZ;
        {
            std::lock_guard<std::mutex> lock(s_VpMutex);
            if (s_HasVP) {
                ImVec2 p0{}, p1{};
                const Math::Vector3 w0{ lx, ly, lz };
                const Math::Vector3 w1{ lx + dirX * 2.0f, ly, lz + dirZ * 2.0f };
                if (Math::WorldToScreen(w0, s_VP, ImVec2(s_ScreenW, s_ScreenH), p0) &&
                    Math::WorldToScreen(w1, s_VP, ImVec2(s_ScreenW, s_ScreenH), p1)) {
                    const float sx = p1.x - p0.x;
                    const float sy = -(p1.y - p0.y); // ImGui Y-down -> Unity UI Y-up
                    const float slen = std::hypot(sx, sy);
                    if (slen > 0.5f) {
                        joyX = sx / slen;
                        joyY = sy / slen;
                    }
                }
            }
        }
        const uintptr_t joysInfo = ReadMem<uintptr_t>(skillUILogicThis + Offsets::SkillUI::LogicJoysInfo);
        if (IsValidPtr(joysInfo)) {
            const uint8_t zero = 0;
            const uint8_t one  = 1;
            const Math::Vector3 joyVec{ joyX, joyY, 0.0f };
            std::memcpy(reinterpret_cast<void*>(joysInfo + Offsets::SkillUI::JoysInfoIsCancel), &zero, 1);
            std::memcpy(reinterpret_cast<void*>(joysInfo + Offsets::SkillUI::JoysInfoOutDeadZone), &one, 1);
            std::memcpy(reinterpret_cast<void*>(joysInfo + Offsets::SkillUI::JoysInfoLastOutDead), &one, 1);
            std::memcpy(reinterpret_cast<void*>(joysInfo + Offsets::SkillUI::JoysInfoOutDeadOnce), &one, 1);
            std::memcpy(reinterpret_cast<void*>(joysInfo + Offsets::SkillUI::JoysInfoStrength), &strength, sizeof(strength));
            std::memcpy(reinterpret_cast<void*>(joysInfo + Offsets::SkillUI::JoysInfoVectorDir), &joyVec, sizeof(joyVec));
            std::memcpy(reinterpret_cast<void*>(joysInfo + Offsets::SkillUI::JoysInfoVectorNorm), &joyVec, sizeof(joyVec));
        }

        // 3. Override PlayerControl->ActionControlAimState casterForward/targetPosition/inputMode=Drag(2)
        using FnGetPC = uintptr_t (*)();
        auto fnGetPC = reinterpret_cast<FnGetPC>(s_Il2CppBase + Offsets::SkillUI::GetPlayerControlRVA);
        const uintptr_t pc = fnGetPC ? fnGetPC() : 0;
        if (IsValidPtr(pc)) {
            const uintptr_t aimState = ReadMem<uintptr_t>(pc + Offsets::SkillUI::PlayerCtrlAimState);
            if (IsValidPtr(aimState)) {
                const Math::Vector3 tWorld{ tx, ty, tz };
                const int32_t dragMode = 2;
                std::memcpy(reinterpret_cast<void*>(aimState + Offsets::SkillUI::AimCasterForward), &worldDir, sizeof(worldDir));
                std::memcpy(reinterpret_cast<void*>(aimState + Offsets::SkillUI::AimTargetPos), &tWorld, sizeof(tWorld));
                std::memcpy(reinterpret_cast<void*>(aimState + Offsets::SkillUI::AimInputMode), &dragMode, sizeof(dragMode));
            }
        }
    };

    writeAimDir();

    using FnSkillUILogicVoid = void (*)(uintptr_t);
    auto fnDown = reinterpret_cast<FnSkillUILogicVoid>(s_Il2CppBase + Offsets::SkillUI::OnSkillJoystickDownRVA);
    auto fnUp   = reinterpret_cast<FnSkillUILogicVoid>(s_Il2CppBase + Offsets::SkillUI::OnSkillJoystickUpRVA);
    fnDown(skillUILogicThis);
    // Re-apply aim direction & manual-drag flags after OnSkillJoystickDown so Down() cannot reset them
    writeAimDir();
    fnUp(skillUILogicThis);

    s_StepTime = Clock::now();
    if (nextState == ComboState::Cooldown) {
        AbortToCooldown("Done");
    } else {
        s_State.store(static_cast<int>(nextState), std::memory_order_release);
    }
#else
    (void)skillUILogicThis;
#endif
}

} // namespace NidaleeCombo
