#pragma once
#include "Math.h"
#include <cstdint>

namespace KalistaAutoE {

struct LocalState {
    bool valid = false;
    bool alive = false;
    uintptr_t localActor = 0;
    uintptr_t heroVtable = 0;
    Math::Vector3 pos{};
    float ad = 0.0f;
    float mp = 0.0f;
    float armorPenFlat = 0.0f;
    float armorPenPercent = 0.0f;
    int eLevel = 0;
    bool eReady = false;
    float eManaCost = 0.0f;
    uintptr_t eSkillUILogic = 0;
    bool hasEBtnPos = false;
    float eBtnScreenX = 0.0f; // Android screen Y-down (overlay space)
    float eBtnScreenY = 0.0f;
};

struct DebugBuffEntry {
    int32_t resId = 0;
    int32_t stackCount = 0;
    int32_t maxStackCount = 0;
    int32_t level = 0;
};

void Init(uintptr_t il2cppBase);
void OnSkillUIUpdate(uintptr_t skillUILogicThis);

// Shared native attribute & buff helpers (used by ESP.cpp as well)
float ReadAttrValue(uintptr_t attrPtr, int attrType, float fallback = 0.0f);
bool IsActorDead(uintptr_t attrPtr, float curHp);
int GetActorSpearStacks(uintptr_t actorPtr);
float ComputeRendDamage(int eLevel, float ad, int stacks, float armor, float armorPenFlat = 0.0f, float armorPenPercent = 0.0f, bool isEpicMonster = false);
bool IsEpicMonsterAttr(uintptr_t attrPtr);

// Live state & debug inspection
LocalState QueryLocalState(float screenW, float screenH);
int CollectActorBuffs(uintptr_t actorPtr, DebugBuffEntry* outBuf, int maxCount);

// Evaluates Auto E every frame; sets atomic g_WantCastE for Game-Thread execution
void Update(float screenW, float screenH, float inputW, float inputH);

// Kept for ABI compatibility
bool PopPendingCastTap(float& outInputX, float& outInputY);

} // namespace KalistaAutoE
