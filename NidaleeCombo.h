#pragma once
#include "Math.h"
#include <cstdint>

namespace NidaleeCombo {

enum class ComboState : int {
    Idle = 0,
    WaitCougar,
    CastW,
    WaitWDamage,
    CastE,
    WaitQ,
    CastQ,
    CastAA,
    Cooldown
};

struct SkillSlotState {
    int level = 0;
    int32_t mainId = 0;
    int32_t resId = 0;
    float range = 0.0f;
    bool ready = false;
};

struct LocalNidaleeState {
    bool valid = false;
    bool alive = false;
    uintptr_t localActor = 0;
    uintptr_t heroVtable = 0;
    Math::Vector3 pos{};
    float boundingRadius = 0.65f;
    float attackRange = 0.0f;
    float ad = 0.0f;
    float ap = 0.0f;
    float mp = 0.0f;
    float magicPenFlat = 0.0f;
    float magicPenPercent = 0.0f;
    SkillSlotState q{};
    SkillSlotState w{};
    SkillSlotState e{};
    SkillSlotState r{};
    bool isCougarForm = false;
};

struct ComboDamageBreakdown {
    float dmgW = 0.0f;
    float dmgE = 0.0f;
    float dmgQ = 0.0f;
    float dmgProc = 0.0f;
    float effectiveMR = 0.0f;
    float total = 0.0f;
};

void Init(uintptr_t il2cppBase);

LocalNidaleeState QueryLocalState();
bool HasHuntedBuff(uintptr_t actorPtr);
float ReadBoundingRadius(uintptr_t attrPtr);
float CalcEdgeDistanceXZ(const Math::Vector3& a, float radA, const Math::Vector3& b, float radB);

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
);

void Update();
void SetViewProj(const Math::Matrix4x4& vp, float screenW, float screenH);
void OnSkillUIUpdate(uintptr_t skillUILogicThis);
void ApplyFrameRateOnGameThread();

ComboState GetState();
const char* GetComboStateName();
const char* GetLastAbortReason();
float GetCurrentTargetDist();
float GetLastStepHpDrop();
void GetLastWAim(float& outDirX, float& outDirZ, int32_t& outTargetId);
void GetLastDamageDebug(ComboDamageBreakdown& outDmg, float& outTargetHp);

} // namespace NidaleeCombo
