#include "KalistaAutoE.h"
#include "Offsets.h"
#include "Config.h"
#if defined(__aarch64__)
#include "And64InlineHook.hpp"
#endif
#include <android/log.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>

#define KLOGI(...) __android_log_print(ANDROID_LOG_INFO,  "WROverlay", __VA_ARGS__)
#define KLOGE(...) __android_log_print(ANDROID_LOG_ERROR, "WROverlay", __VA_ARGS__)

namespace KalistaAutoE {

namespace {

uintptr_t s_Il2CppBase = 0;
std::atomic<bool> g_WantCastE{false};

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

uintptr_t FindESkillUILogic() {
    if (!IsValidPtr(s_Il2CppBase)) return 0;
    const uintptr_t klass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::SkillUI::BattleSkillJoystickUILogicTypeInfo);
    if (!IsValidPtr(klass)) return 0;
    const uintptr_t stat = ReadMem<uintptr_t>(klass + Offsets::EntityManager::KlassStaticFields);
    if (!IsValidPtr(stat)) return 0;
    const uintptr_t inst = ReadMem<uintptr_t>(stat + Offsets::SkillUI::StaticInstance);
    if (!IsValidPtr(inst)) return 0;

    const uintptr_t listPtr = ReadMem<uintptr_t>(inst + Offsets::SkillUI::SkillUILogicsList);
    if (!IsValidPtr(listPtr)) return 0;
    const uintptr_t items = ReadMem<uintptr_t>(listPtr + Offsets::SkillUI::ListItems);
    const int32_t size = ReadMem<int32_t>(listPtr + Offsets::SkillUI::ListSize);
    if (!IsValidPtr(items) || size <= 0 || size > 32) return 0;

    for (int32_t i = 0; i < size; ++i) {
        const uintptr_t logic = ReadMem<uintptr_t>(items + Offsets::SkillUI::ArrayFirstElem + static_cast<size_t>(i) * sizeof(uintptr_t));
        if (!IsValidPtr(logic)) continue;
        const int32_t slotIdx = ReadMem<int32_t>(logic + Offsets::SkillUI::LogicSlotIndex);
        if (slotIdx == Offsets::Skill::kSlotIndexE) {
            return logic;
        }
    }
    return 0;
}

} // namespace

void Init(uintptr_t il2cppBase) {
    s_Il2CppBase = il2cppBase;
}

void OnSkillUIUpdate(uintptr_t skillUILogicThis) {
#if defined(__aarch64__)
    if (!IsValidPtr(skillUILogicThis) || !IsValidPtr(s_Il2CppBase)) return;
    if (!g_WantCastE.load(std::memory_order_acquire)) return;

    const int32_t slotIdx = ReadMem<int32_t>(skillUILogicThis + Offsets::SkillUI::LogicSlotIndex);
    if (slotIdx == Offsets::Skill::kSlotIndexE) {
        if (g_WantCastE.exchange(false, std::memory_order_acq_rel)) {
            using FnSkillUILogicVoid = void (*)(uintptr_t);
            auto fnDown = reinterpret_cast<FnSkillUILogicVoid>(s_Il2CppBase + Offsets::SkillUI::OnSkillJoystickDownRVA);
            auto fnUp   = reinterpret_cast<FnSkillUILogicVoid>(s_Il2CppBase + Offsets::SkillUI::OnSkillJoystickUpRVA);
            fnDown(skillUILogicThis);
            fnUp(skillUILogicThis);
        }
    }
#else
    (void)skillUILogicThis;
#endif
}

float ReadAttrValue(uintptr_t attrPtr, int attrType, float fallback) {
    if (!IsValidPtr(attrPtr) || attrType < 0) return fallback;
    const uintptr_t vecBegin = ReadMem<uintptr_t>(attrPtr + Offsets::Attr::AttrVecBegin);
    const uintptr_t vecEnd   = ReadMem<uintptr_t>(attrPtr + Offsets::Attr::AttrVecEnd);
    if (!IsValidPtr(vecBegin) || !IsValidPtr(vecEnd) || vecEnd <= vecBegin) return fallback;

    const ptrdiff_t count = static_cast<ptrdiff_t>((vecEnd - vecBegin) / sizeof(uintptr_t));
    if (attrType >= count || count > 256) return fallback;

    const uintptr_t entry = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(attrType) * sizeof(uintptr_t));
    if (!IsValidPtr(entry)) return fallback;

    const int64_t raw = ReadMem<int64_t>(entry + Offsets::Attr::AttrEntryValue);
    const float val = static_cast<float>(raw) / 16384.0f;
    return std::isfinite(val) ? val : fallback;
}

bool IsActorDead(uintptr_t attrPtr, float curHp) {
    if (!IsValidPtr(attrPtr)) return true;
    if (ReadMem<uint8_t>(attrPtr + Offsets::Attr::ForceDeadFlag) != 0) return true;
    if (curHp <= 0.0f) return true;
    if (ReadMem<int32_t>(attrPtr + Offsets::Attr::LifeStateInt) == 2) return true;
    return false;
}

int CollectActorBuffs(uintptr_t actorPtr, DebugBuffEntry* outBuf, int maxCount) {
    if (!IsValidPtr(actorPtr) || !outBuf || maxCount <= 0) return 0;
    const uintptr_t buffMgr = ReadMem<uintptr_t>(actorPtr + Offsets::Hero::BuffMgrPtr);
    if (!IsValidPtr(buffMgr)) return 0;

    const uintptr_t vecBegin = ReadMem<uintptr_t>(buffMgr + Offsets::Buff::BuffsVecBegin);
    const uintptr_t vecEnd   = ReadMem<uintptr_t>(buffMgr + Offsets::Buff::BuffsVecEnd);
    if (!IsValidPtr(vecBegin) || !IsValidPtr(vecEnd) || vecEnd <= vecBegin) return 0;

    const int rawCount = static_cast<int>((vecEnd - vecBegin) / sizeof(uintptr_t));
    if (rawCount <= 0 || rawCount > 256) return 0;
    const int count = std::min(rawCount, std::min(maxCount, 128));
    int outCount = 0;

    for (int i = 0; i < count; ++i) {
        const uintptr_t buff = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(i) * sizeof(uintptr_t));
        if (!IsValidPtr(buff)) continue;

        DebugBuffEntry e{};
        e.resId         = ReadMem<int32_t>(buff + Offsets::Buff::ResId);
        e.stackCount    = ReadMem<int32_t>(buff + Offsets::Buff::StackCount);
        e.maxStackCount = ReadMem<int32_t>(buff + Offsets::Buff::MaxStackCount);
        e.level         = ReadMem<int32_t>(buff + Offsets::Buff::Level);
        outBuf[outCount++] = e;
    }
    return outCount;
}

int GetActorSpearStacks(uintptr_t actorPtr) {
    if (!IsValidPtr(actorPtr)) return 0;
    const uintptr_t buffMgr = ReadMem<uintptr_t>(actorPtr + Offsets::Hero::BuffMgrPtr);
    if (!IsValidPtr(buffMgr)) return 0;

    const uintptr_t vecBegin = ReadMem<uintptr_t>(buffMgr + Offsets::Buff::BuffsVecBegin);
    const uintptr_t vecEnd   = ReadMem<uintptr_t>(buffMgr + Offsets::Buff::BuffsVecEnd);
    if (!IsValidPtr(vecBegin) || !IsValidPtr(vecEnd) || vecEnd <= vecBegin) return 0;

    const int rawCount = static_cast<int>((vecEnd - vecBegin) / sizeof(uintptr_t));
    if (rawCount <= 0 || rawCount > 256) return 0;
    const int count = std::min(rawCount, 128);

    const int stackOff = (g_Config.kalistaBuffStackOffset >= 0x18 && g_Config.kalistaBuffStackOffset <= 0x60)
        ? g_Config.kalistaBuffStackOffset
        : static_cast<int>(Offsets::Buff::StackCount);

    int bestStackable = 0;
    int fallbackCount = 0;

    for (int i = 0; i < count; ++i) {
        const uintptr_t buff = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(i) * sizeof(uintptr_t));
        if (!IsValidPtr(buff)) continue;
        const int32_t resId = ReadMem<int32_t>(buff + Offsets::Buff::ResId);
        const bool match = (g_Config.kalistaSpearBuffId != 0)
            ? (resId == g_Config.kalistaSpearBuffId)
            : ((resId / 1000) == Offsets::Buff::kKalistaEPrefix);
        if (!match) continue;

        const int32_t curStk = ReadMem<int32_t>(buff + stackOff);
        const int32_t maxStk = ReadMem<int32_t>(buff + Offsets::Buff::MaxStackCount);

        if (g_Config.kalistaSpearBuffId != 0) {
            return (curStk > 0 && curStk < 500) ? curStk : 1;
        }
        if (maxStk > 1 && curStk > 0 && curStk < 500) {
            if (curStk > bestStackable) bestStackable = curStk;
        } else {
            fallbackCount = 1;
        }
    }
    return (bestStackable > 0) ? bestStackable : fallbackCount;
}

bool IsEpicMonsterAttr(uintptr_t attrPtr) {
    if (!IsValidPtr(attrPtr)) return false;
    // Verified live on FY233291004F: Normal camps have MonsterByte=0x01 (flags=0x100),
    // Epic Monsters (Baron/Dragon/Herald) have MonsterByte=0x02 (flags=0x200).
    return (ReadMem<uint8_t>(attrPtr + Offsets::Attr::MonsterByte) & 0x2u) != 0u;
}

float ComputeRendDamage(int eLevel, float ad, int stacks, float armor, float armorPenFlat, float armorPenPercent, bool isEpicMonster) {
    if (eLevel <= 0 || stacks <= 0) return 0.0f;
    const int idx = std::clamp(eLevel - 1, 0, 4);
    const float base = g_Config.kalistaEBaseDmg[idx] + (ad * g_Config.kalistaEBaseAdRatio);
    const float extra = static_cast<float>(stacks - 1) * (g_Config.kalistaEExtraDmg[idx] + ad * g_Config.kalistaEExtraAdRatio[idx]);
    float rawDmg = base + extra;

    float penPct = (armorPenPercent > 1.0f) ? (armorPenPercent * 0.01f) : armorPenPercent;
    penPct = std::clamp(penPct, 0.0f, 1.0f);
    const float effectiveArmor = std::max(0.0f, armor * (1.0f - penPct) - std::max(0.0f, armorPenFlat));
    const float mitigation = 100.0f / (100.0f + effectiveArmor);

    if (isEpicMonster) {
        const int capIdx = std::clamp(eLevel - 1, 0, 3);
        const float cap = (g_Config.epicECapOverride > 1.0f)
            ? g_Config.epicECapOverride
            : g_Config.epicMonsterDamageCap[capIdx];
        rawDmg *= std::clamp(g_Config.epicMonsterMultiplier, 0.10f, 1.50f);
        if (g_Config.epicCapBeforeArmor) {
            rawDmg = std::min(rawDmg, cap);
            return rawDmg * mitigation;
        }
        return std::min(rawDmg * mitigation, cap);
    }
    return rawDmg * mitigation;
}

LocalState QueryLocalState(float screenW, float screenH) {
    LocalState st{};
    if (!IsValidPtr(s_Il2CppBase)) return st;

    const uintptr_t fevisiKlass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::EntityManager::FEVisiTypeInfo);
    if (!IsValidPtr(fevisiKlass)) return st;
    const uintptr_t fevisiStat = ReadMem<uintptr_t>(fevisiKlass + Offsets::EntityManager::KlassStaticFields);
    if (!IsValidPtr(fevisiStat)) return st;

    const uintptr_t myHeroVisi = ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::MyHeroVisi);
    const uintptr_t myActorMgd = IsValidPtr(myHeroVisi) ? ReadMem<uintptr_t>(myHeroVisi + Offsets::EntityManager::ActorVisiToActor) : 0;
    const uintptr_t localPtr   = IsValidPtr(myActorMgd) ? ReadMem<uintptr_t>(myActorMgd + Offsets::EntityManager::ManagedNativeInst) : 0;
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
        st.alive = !IsActorDead(attr, curHp);
        st.ad = ReadAttrValue(attr, Offsets::Attr::kAttrAttack, 0.0f);
        st.mp = ReadAttrValue(attr, Offsets::Attr::kAttrMp, 0.0f);
        st.armorPenFlat    = ReadAttrValue(attr, Offsets::Attr::kAttrArmorPierce, 0.0f);
        st.armorPenPercent = ReadAttrValue(attr, Offsets::Attr::kAttrArmorPierceRate, 0.0f);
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
                if (ReadMem<int32_t>(slot + Offsets::Skill::SlotIndex) == Offsets::Skill::kSlotIndexE) {
                    st.eLevel = ReadMem<int32_t>(slot + Offsets::Skill::SlotLevel);
                    const int64_t joyCdRaw = ReadMem<int64_t>(slot + Offsets::Skill::SlotJoystickCd);
                    const uintptr_t skill = ReadMem<uintptr_t>(slot + Offsets::Skill::SlotCurrentSkill);
                    if (IsValidPtr(skill) && st.eLevel > 0) {
                        const bool canCast = ReadMem<uint8_t>(skill + Offsets::Skill::SkillCanBeCast) != 0;
                        st.eManaCost = static_cast<float>(ReadMem<int64_t>(skill + Offsets::Skill::SkillConsumeNum)) / 16384.0f;
                        const uintptr_t cdTrigger = skill + Offsets::Skill::SkillCdTrigger;
                        const uintptr_t cdNode = ReadMem<uintptr_t>(cdTrigger + Offsets::Skill::CdTriggerNode);
                        const bool onCd = IsValidPtr(cdNode) ? (ReadMem<uint8_t>(cdNode + Offsets::Skill::CdNodeIsOnCd) != 0) : false;
                        st.eReady = canCast && !onCd && (joyCdRaw <= 0) && (st.mp >= st.eManaCost);
                    }
                    break;
                }
            }
        }
    }

    st.eSkillUILogic = FindESkillUILogic();
    (void)screenW;
    (void)screenH;
    return st;
}

void Update(float screenW, float screenH, float inputW, float inputH) {
    (void)inputW;
    (void)inputH;
    if (!g_Config.autoEEnabled) return;

    const LocalState st = QueryLocalState(screenW, screenH);
    if (!st.valid || !st.alive || st.eLevel <= 0 || !st.eReady) return;

    const uintptr_t fevisiKlass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::EntityManager::FEVisiTypeInfo);
    const uintptr_t fevisiStat = IsValidPtr(fevisiKlass) ? ReadMem<uintptr_t>(fevisiKlass + Offsets::EntityManager::KlassStaticFields) : 0;
    if (!IsValidPtr(fevisiStat)) return;

    const float margin = std::clamp(g_Config.autoESafetyMargin, 50.0f, 120.0f) * 0.01f;
    const float maxRange = std::max(1.0f, g_Config.autoERange);

    auto checkTeam = [&](uintptr_t teamPtr, bool isNeutralTeam, bool requireEpicOnly) -> bool {
        if (!IsValidPtr(teamPtr)) return false;
        const uintptr_t members = ReadMem<uintptr_t>(teamPtr + Offsets::EntityManager::TeamMembers);
        const uintptr_t listObj = IsValidPtr(members) ? ReadMem<uintptr_t>(members + Offsets::EntityManager::ShellListInnerList) : 0;
        const uintptr_t vec = IsValidPtr(listObj) ? ReadMem<uintptr_t>(listObj + Offsets::EntityManager::ShellListVector) : 0;
        if (!IsValidPtr(vec)) return false;

        const uintptr_t vecBegin = ReadMem<uintptr_t>(vec);
        const uintptr_t vecEnd   = ReadMem<uintptr_t>(vec + sizeof(uintptr_t));
        if (!IsValidPtr(vecBegin) || !IsValidPtr(vecEnd) || vecEnd <= vecBegin) return false;

        const int count = std::min(static_cast<int>((vecEnd - vecBegin) / sizeof(uintptr_t)), 96);
        for (int i = 0; i < count; ++i) {
            const uintptr_t actor = ReadMem<uintptr_t>(vecBegin + static_cast<size_t>(i) * sizeof(uintptr_t));
            if (!IsValidPtr(actor) || actor == st.localActor) continue;

            const bool isHero = (ReadMem<uintptr_t>(actor + Offsets::Hero::VTable) == st.heroVtable);
            if (!isNeutralTeam) {
                if (isHero && !g_Config.autoEChampions) continue;
                if (!isHero && !g_Config.autoEMinions) continue;
            } else {
                if (!g_Config.autoEJungle) continue;
            }

            const uintptr_t attr = ReadMem<uintptr_t>(actor + Offsets::Hero::AttrPtr);
            if (!IsValidPtr(attr)) continue;
            const bool isEpic = isNeutralTeam && IsEpicMonsterAttr(attr);
            if (isNeutralTeam) {
                const bool isMonster = (ReadMem<uint8_t>(attr + Offsets::Attr::MonsterByte) & 0x3) != 0;
                if (!isMonster) continue;
                if (requireEpicOnly && !isEpic) continue;
            }

            const float curHp = static_cast<float>(ReadMem<int64_t>(attr + Offsets::Attr::CurHpFix64)) / 16384.0f;
            if (IsActorDead(attr, curHp)) continue;

            const uintptr_t trans = ReadMem<uintptr_t>(actor + Offsets::Hero::TransformPtr);
            if (!IsValidPtr(trans)) continue;
            const Math::Vector3 pos{
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosX) / 16384.0f,
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosY) / 16384.0f,
                ReadMem<int32_t>(trans + Offsets::Hero::TransPosZ) / 16384.0f
            };
            if (!pos.IsFinite() || st.pos.DistanceTo(pos) > maxRange) continue;

            const int stacks = GetActorSpearStacks(actor);
            if (stacks <= 0) continue;

            const float armor = ReadAttrValue(attr, Offsets::Attr::kAttrArmor, 0.0f);
            const float dmg = ComputeRendDamage(st.eLevel, st.ad, stacks, armor, st.armorPenFlat, st.armorPenPercent, isEpic) * margin;
            if (dmg >= curHp) {
                // Signal Game-Thread SkillUILogic::Update hook for 0ms direct CastSkill call
                g_WantCastE.store(true, std::memory_order_release);
                return true;
            }
        }
        return false;
    };

    const uintptr_t neutralTeam = ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::NeutralTeam);
    const uintptr_t enemyTeam   = ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::EnemyTeam);

    if (g_Config.autoEJungle && checkTeam(neutralTeam, true, true)) return;
    if (g_Config.autoEJungle && checkTeam(neutralTeam, true, false)) return;
    if (checkTeam(enemyTeam, false, false)) return;
}

bool PopPendingCastTap(float& outInputX, float& outInputY) {
    (void)outInputX;
    (void)outInputY;
    return false;
}

} // namespace KalistaAutoE
