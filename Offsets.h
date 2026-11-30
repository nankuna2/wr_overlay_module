#pragma once
#include <cstdint>
#include <cstddef>

namespace Offsets {

    // Base modules (Android ARM64 Internal)
    inline constexpr const char* kIl2CppModule = "libil2cpp.so";
    inline constexpr const char* kUnityModule  = "libunity.so";
    inline constexpr const char* kEngineModule = "libFEProj.so";

    // Verified from wildrift_dump_output/dump.cs (UnityEngine.Camera, libil2cpp.so)
    // and live RAM / disassembly of libunity.so
    namespace Camera {
        inline constexpr uintptr_t GetMain                = 0x73924E8; // Camera.get_main()
        inline constexpr uintptr_t GetFieldOfView         = 0x739029C; // Camera.get_fieldOfView()
        inline constexpr uintptr_t SetFieldOfView         = 0x73902E4; // Camera.set_fieldOfView(float)
        inline constexpr uintptr_t GetWorldToCameraMatrix = 0x7391618; // Camera.get_worldToCameraMatrix()
        inline constexpr uintptr_t GetProjectionMatrix    = 0x739175C; // Camera.get_projectionMatrix()
        inline constexpr uintptr_t WorldToScreenPoint     = 0x7391DF8; // Camera.WorldToScreenPoint(Vector3)

        // Pure-memory chain in libunity.so (works on both x86_64 MuMuPlayer & ARM64)
        inline constexpr uintptr_t TagManagerPtr          = 0x19910C0; // libunity.so + 0x19910C0 -> TagManager*
        inline constexpr ptrdiff_t TagManagerArray        = 0x0;       // dense_hash_map bucket array
        inline constexpr ptrdiff_t TagManagerMask         = 0x8;       // uint32_t bucket mask
        inline constexpr ptrdiff_t GameObjectCompArr      = 0x30;      // GameObject -> ComponentPair[]
        inline constexpr ptrdiff_t GameObjectCompCount    = 0x40;      // uint32_t component count
        inline constexpr ptrdiff_t NativeEnabled          = 0x38;      // uint8_t m_Enabled
        inline constexpr ptrdiff_t NativeWorldToCam       = 0x80;      // Matrix4x4
        inline constexpr ptrdiff_t NativeProjection       = 0xC0;      // Matrix4x4
        inline constexpr ptrdiff_t NativeViewProj         = 0x100;     // Matrix4x4 (Proj * View)
        inline constexpr ptrdiff_t NativeFieldOfView      = 0x180;     // float m_FieldOfView
        inline constexpr ptrdiff_t HeroVisiCamController  = 0x128;     // BattleActorVisi.cameraControllerInstance
        inline constexpr ptrdiff_t CamCtrlCameraTransform = 0x30;      // CameraController.cameraTransform (Transform*)
        inline constexpr ptrdiff_t CamCtrlBattleCamera    = 0x38;      // CameraController.battleCamera (UnityEngine.Camera*)
        inline constexpr uintptr_t TransformGetPosRVA     = 0x70E264C; // UnityEngine.Transform::get_position()
        inline constexpr uintptr_t TransformSetPosRVA     = 0x70E26F0; // UnityEngine.Transform::set_position(Vector3)
        inline constexpr uintptr_t TransformGetForwardRVA = 0x70E2F94; // UnityEngine.Transform::get_forward()
        inline constexpr ptrdiff_t CamCtrlFovComponent    = 0x98;      // CameraController.fovComponent
        inline constexpr ptrdiff_t FovCompDefaultFov      = 0x20;      // CameraFovComponent.defaultFov
        inline constexpr ptrdiff_t FovCompTargetFov       = 0x24;      // CameraFovComponent.targetFov
        inline constexpr ptrdiff_t FovCompCurFov          = 0x28;      // CameraFovComponent.curFov
        inline constexpr ptrdiff_t CamCtrlMaxFov          = 0x160;     // CameraController.maxFov (float)
        inline constexpr ptrdiff_t CamCtrlMinFov          = 0x164;     // CameraController.minFov (float)
        inline constexpr ptrdiff_t CamCtrlInitLocalPos    = 0x1A0;     // CameraController.initCameraLocalPos (Vector3: 0, 16.5, -10.5)
        inline constexpr ptrdiff_t CamCtrlRedDefaultOff   = 0x1AC;     // CameraController.redDefaultCameraOffset (Vector3)
        inline constexpr ptrdiff_t CamCtrlOnlyUseInitPos  = 0x1C4;     // CameraController.onlyUseInitCameraLocalPos (bool)
        inline constexpr ptrdiff_t CamCtrlDragLocalPos    = 0x1C8;     // CameraController.dragScreenCameraLocalPosition (Vector3)
        inline constexpr uintptr_t HeightOffset           = 0x1A4;     // initCameraLocalPos.y (height)
    }

    // Entity / Hero Manager (FEVisi static_fields in libil2cpp.so, verified in PID 5223)
    namespace EntityManager {
        inline constexpr uintptr_t FEVisiTypeInfo         = 0xE9E4AB0; // libil2cpp.so + 0xE9E4AB0 -> Klass*
        inline constexpr ptrdiff_t KlassStaticFields      = 0xB8;      // Il2CppClass::static_fields
        inline constexpr ptrdiff_t MyTeam                 = 0x10;      // FEVisi._myTeam (BattleTeam*)
        inline constexpr ptrdiff_t NeutralTeam            = 0x18;      // FEVisi._neutralTeam (BattleTeam*)
        inline constexpr ptrdiff_t EnemyTeam              = 0x20;      // FEVisi._enemyTeam (BattleTeam*)
        inline constexpr ptrdiff_t MyHeroVisi             = 0x30;      // FEVisi._myHero (BattleActorVisi*)
        inline constexpr ptrdiff_t AlwaysShowForRecorder  = 0x52;      // FEVisi.alwaysShowForRecorder (bool)
        inline constexpr ptrdiff_t FEVisiBattle           = 0x60;      // FEVisi.<battle> (Battle*)
        inline constexpr ptrdiff_t BattleToBattleFow      = 0xD0;      // Battle._battleFow (BattleFow*)
        inline constexpr ptrdiff_t BattleFowNativeInst    = 0x18;      // BattleFow.__InstanceLongValue
        inline constexpr ptrdiff_t NativeFowEnabled       = 0x18;      // native BattleFow.enabled (uint8_t)
        inline constexpr ptrdiff_t ActorVisiToActor       = 0xA0;      // BattleActorVisi._actor (BattleActor*)
        inline constexpr ptrdiff_t ManagedNativeInst      = 0x10;      // FixGameObject.__Instance
        inline constexpr ptrdiff_t TeamMembers            = 0x20;      // BattleTeam._members (MessUpShellList*)
        inline constexpr ptrdiff_t ShellListInnerList     = 0x20;      // MessUpShellList._list (LGameVector*)
        inline constexpr ptrdiff_t ShellListVector        = 0x10;      // LGameVector.__Instance {begin, end}

        inline constexpr uintptr_t Instance               = 0xE9E4AB0; // Alias for FEVisiTypeInfo
        inline constexpr uintptr_t HeroList               = 0x0;
        inline constexpr uintptr_t HeroCount              = 0x0;
        inline constexpr uintptr_t LocalPlayer            = 0x0;
    }

    // Native BattleActor* field offsets (verified in libFEProj_full.so, libil2cpp.so, & PID 5223)
    namespace Hero {
        inline constexpr ptrdiff_t VTable                 = 0x0;       // BattleHero vtable (matched dynamically vs local)
        inline constexpr ptrdiff_t TransformPtr           = 0x20;      // FixTransform*
        inline constexpr ptrdiff_t TransPosX              = 0x18;      // int32_t Q14 (/ 16384.0f)
        inline constexpr ptrdiff_t TransPosY              = 0x20;      // int32_t Q14 (/ 16384.0f)
        inline constexpr ptrdiff_t TransPosZ              = 0x28;      // int32_t Q14 (/ 16384.0f)
        inline constexpr ptrdiff_t Camp                   = 0x80;      // int32_t BattleActor::get_camp
        inline constexpr ptrdiff_t AttrPtr                = 0xC0;      // native ActorComponentAttribute*
        inline constexpr ptrdiff_t SkillMgrPtr            = 0xD0;      // native ActorComponentSkillMgr* (BattleActor::get_skillMgr)
        inline constexpr ptrdiff_t BuffMgrPtr             = 0xE0;      // native ActorComponentBuffMgr* (BattleActor::get_buffMgr)
        inline constexpr ptrdiff_t AttrCurHp              = 0x150;     // int64_t Q16 (/ 65536.0f)
        inline constexpr ptrdiff_t HeroId                 = 0x18;      // uint32_t objId (BattleActor::get_objId)
        inline constexpr ptrdiff_t ResId                  = 0x2C;      // int32_t ResID (BattleActor::get_ResID)
        inline constexpr ptrdiff_t Position               = 0x18;
        inline constexpr ptrdiff_t CurrentHp              = 0x150;
        inline constexpr ptrdiff_t HeroNamePtr            = 0x0;
    }

    // Native ActorComponentAttribute* sub-offsets (verified in libFEProj_full.so)
    namespace Attr {
        inline constexpr ptrdiff_t ForceDeadFlag          = 0x32;      // uint8_t (BattleActor_IsDeadSync)
        inline constexpr ptrdiff_t AliveGuardFlag         = 0x74;      // int32_t (>= 1 checks hp > 0)
        inline constexpr ptrdiff_t TypeFlags32            = 0x88;      // uint32_t bitfield (bit 1: monsterNormal, bit 2: monsterEpic)
        inline constexpr ptrdiff_t MonsterByte            = 0x89;      // uint8_t (& 0x3 != 0 => IsMonster)
        inline constexpr ptrdiff_t BoundingRadius         = 0x130;     // int64_t Q14 (ActorComponentAttribute::get_radius 0x5E6AA48)
        inline constexpr ptrdiff_t CurHpFix64             = 0x150;     // int64_t Q14 (/ 16384.0f)
        inline constexpr ptrdiff_t LifeStateInt           = 0x22C;     // int32_t (== 2 => Dead)
        // Attribute vector (active layout verified in libFEProj_full.so 0x14af5ec & PID 5223):
        // Attr + 0x1D0 + 0x28 = 0x1F8 (begin), +0x200 (end); entry + 0x68 = Q14 Fix64
        inline constexpr ptrdiff_t AttrVecBegin           = 0x1F8;     // AttrEntry**
        inline constexpr ptrdiff_t AttrVecEnd             = 0x200;     // AttrEntry**
        inline constexpr ptrdiff_t AttrEntryValue         = 0x68;      // int64_t Q14 (/ 16384.0f)

        // FrameEngine.Common.AttrType enum (dump.cs TypeDefIndex: 37390)
        inline constexpr int kAttrHp                      = 1;
        inline constexpr int kAttrMaxHp                   = 2;
        inline constexpr int kAttrMp                      = 5;
        inline constexpr int kAttrMaxMp                   = 6;
        inline constexpr int kAttrAttack                  = 8;         // Total Attack Damage (AD)
        inline constexpr int kAttrArmor                   = 9;         // Physical Armor
        inline constexpr int kAttrArmorPierce             = 10;        // Flat Armor Penetration (ATTR_ARMOR_PIERCE)
        inline constexpr int kAttrArmorPierceRate         = 11;        // % Armor Penetration (ATTR_ARMOR_PIERCE_RATE)
        inline constexpr int kAttrMagic                   = 16;        // Ability Power (ATTR_MAGIC)
        inline constexpr int kAttrMagicDef                = 17;        // Magic Resist (ATTR_MAGIC_DEF)
        inline constexpr int kAttrMagicPierce             = 18;        // Flat Magic Penetration (ATTR_MD_PIERCE)
        inline constexpr int kAttrMagicPierceRate         = 19;        // % Magic Penetration (ATTR_MD_PIERCE_RATE)
    }

    // Native ActorComponentBuffMgr* & ActorBuff* (verified live in PID 5223)
    namespace Buff {
        inline constexpr ptrdiff_t BuffsVecBegin          = 0x30;      // std::vector<ActorBuff*>.begin on native BuffMgr
        inline constexpr ptrdiff_t BuffsVecEnd            = 0x38;      // std::vector<ActorBuff*>.end on native BuffMgr
        inline constexpr ptrdiff_t StackCount             = 0x20;      // int32_t current stack count (verified live: 31/999, 4/10)
        inline constexpr ptrdiff_t MaxStackCount          = 0x24;      // int32_t max stack count (verified live)
        inline constexpr ptrdiff_t ResId                  = 0x28;      // int32_t (ActorBuff::get_resId)
        inline constexpr ptrdiff_t Level                  = 0x30;      // int32_t (ActorBuff::get_level)
        inline constexpr int kKalistaEPrefix              = 31344;     // resId / 1000 == 31344 (31344031, 31344101, 31344141)
    }

    // Native ActorComponentSkillMgr*, SkillSlot*, ActorSkill* (verified live in PID 5223)
    namespace Skill {
        inline constexpr ptrdiff_t SlotsVecBegin          = 0x98;      // std::vector<SkillSlot*>.begin on native SkillMgr
        inline constexpr ptrdiff_t SlotsVecEnd            = 0xA0;      // std::vector<SkillSlot*>.end on native SkillMgr
        inline constexpr ptrdiff_t SlotLevel              = 0x30;      // int32_t (SkillSlot::get_level)
        inline constexpr ptrdiff_t SlotMainId             = 0x34;      // int32_t (SkillSlot::get_mainID)
        inline constexpr ptrdiff_t SlotCurrentSkill       = 0x98;      // native ActorSkill* (SkillSlot::get_currentSkill)
        inline constexpr ptrdiff_t SlotIndex              = 0xB8;      // int32_t (SkillSlot::get_index; Skill3 / E = 3)
        inline constexpr ptrdiff_t SlotJoystickCd         = 0xC8;      // int64_t Q14 (SkillSlot::get_joystickCd)
        inline constexpr ptrdiff_t SkillCanBeCast         = 0x1A;      // uint8_t (ActorSkill::get_canBeCast)
        inline constexpr ptrdiff_t SkillResId             = 0x44;      // int32_t (ActorSkill::get_resId)
        inline constexpr ptrdiff_t SkillCurRange          = 0x68;      // int64_t Q14 (ActorSkill::get__curRange)
        inline constexpr ptrdiff_t SkillConsumeNum        = 0xD0;      // int64_t Q14 (ActorSkill::get_consumeNum)
        inline constexpr ptrdiff_t SkillCdTrigger         = 0x420;     // native SkillCDTrigger* (ActorSkill::IsReady)
        inline constexpr ptrdiff_t CdTriggerNode          = 0x20;      // native SkillCDNode*
        inline constexpr ptrdiff_t CdNodeIsOnCd           = 0x18;      // uint8_t (!= 0 => on cooldown)
        inline constexpr int kSlotIndexAA                 = 0;         // SkillSlotIndex.IndexEnum.BaseAttack
        inline constexpr int kSlotIndexQ                  = 1;         // SkillSlotIndex.IndexEnum.Skill1
        inline constexpr int kSlotIndexW                  = 2;         // SkillSlotIndex.IndexEnum.Skill2
        inline constexpr int kSlotIndexE                  = 3;         // SkillSlotIndex.IndexEnum.Skill3
        inline constexpr int kSlotIndexR                  = 4;         // SkillSlotIndex.IndexEnum.Skill4
    }

    // Unity 120Hz Unlock RVAs (verified in dump.cs)
    namespace Graphics {
        inline constexpr uintptr_t AppSetTargetFrameRateRVA  = 0x738DEE8; // Application.set_targetFrameRate(int)
        inline constexpr uintptr_t QualitySetVSyncCountRVA   = 0x73A001C; // QualitySettings.set_vSyncCount(int)
    }

    // Managed UI Hierarchy for automatic E button screen coordinates / native cast
    namespace SkillUI {
        inline constexpr uintptr_t BattleSkillJoystickUILogicTypeInfo = 0xE9DAAE8; // script.json
        inline constexpr ptrdiff_t StaticInstance         = 0x0;       // BattleSkillJoystickUILogic._instance
        inline constexpr ptrdiff_t SkillUILogicsList      = 0x20;      // List<SkillUILogic>
        inline constexpr ptrdiff_t ListItems              = 0x10;      // System.Collections.Generic.List._items
        inline constexpr ptrdiff_t ListSize               = 0x18;      // System.Collections.Generic.List._size
        inline constexpr ptrdiff_t ArrayFirstElem         = 0x20;      // Il2CppArray data start
        inline constexpr ptrdiff_t LogicSlotIndex         = 0xB8;      // SkillUILogic._curSlotIndex
        inline constexpr ptrdiff_t LogicJoystick          = 0x48;      // SkillUILogic.joystick (SkillJoystick*)
        inline constexpr ptrdiff_t LogicJoysInfo          = 0x60;      // SkillUILogic.joysInfomation (SkillJoysInfomation*)
        inline constexpr ptrdiff_t WatchForward           = 0xD8;      // SkillUILogic.watchForward (Vector3)
        inline constexpr ptrdiff_t WatchStrength          = 0xE4;      // SkillUILogic.watchStrength (float)
        inline constexpr ptrdiff_t WatchIsCancel          = 0xEC;      // SkillUILogic.watchIsCancel (bool)
        inline constexpr ptrdiff_t JoysInfoIsCancel       = 0x10;      // SkillJoysInfomation.isCancle (bool)
        inline constexpr ptrdiff_t JoysInfoOutDeadZone    = 0x11;      // SkillJoysInfomation.isMoveOutOfDeadZone (bool)
        inline constexpr ptrdiff_t JoysInfoLastOutDead    = 0x12;      // SkillJoysInfomation.lastMoveOutOfDeadZone (bool)
        inline constexpr ptrdiff_t JoysInfoOutDeadOnce    = 0x13;      // SkillJoysInfomation.isMoveOutOfDeadZoneOnce (bool)
        inline constexpr ptrdiff_t JoysInfoStrength       = 0x14;      // SkillJoysInfomation._joystickStrength (float)
        inline constexpr ptrdiff_t JoysInfoVectorDir      = 0x24;      // SkillJoysInfomation._vectorDir (Vector3)
        inline constexpr ptrdiff_t JoysInfoVectorNorm     = 0x30;      // SkillJoysInfomation._vectorNormalized (Vector3)
        inline constexpr uintptr_t GetPlayerControlRVA    = 0x68C8388; // PlayerControl BattleManager::get_playerControl()
        inline constexpr ptrdiff_t PlayerCtrlAimState     = 0x58;      // PlayerControl.ActionControlAimState*
        inline constexpr ptrdiff_t AimCasterForward       = 0x60;      // ActionControlAimState.casterForward (Vector3)
        inline constexpr ptrdiff_t AimTargetPos           = 0x84;      // ActionControlAimState.targetPosition (Vector3)
        inline constexpr ptrdiff_t AimInputMode           = 0xA8;      // ActionControlAimState.inputMode (ActionInputMode)
        inline constexpr ptrdiff_t JoystickCachedPos      = 0xA8;      // ETCJoystickSimple.cachedJoystickPos (Vector3)
        inline constexpr ptrdiff_t JoystickLastUIPos      = 0xC0;      // ETCJoystickSimple.lastFingerUIPos (Vector2)
        inline constexpr ptrdiff_t JoystickCurScreenPos   = 0xD0;      // ETCJoystickSimple.curFingerScreenPos (Vector2, Unity Y-up)
        inline constexpr ptrdiff_t JoystickLeftLimit      = 0xFC;      // float _leftLimit
        inline constexpr ptrdiff_t JoystickRightLimit     = 0x100;     // float _rightLimit
        inline constexpr ptrdiff_t JoystickBottomLimit    = 0x104;     // float _bottomLimit
        inline constexpr ptrdiff_t JoystickTopLimit       = 0x108;     // float _topLimit
        inline constexpr uintptr_t UpdateRVA              = 0x6541E60; // SkillUILogic::Update() [Game Thread]
        inline constexpr uintptr_t OnSkillJoystickDownRVA = 0x654E214; // SkillUILogic::OnSkillJoystickDown()
        inline constexpr uintptr_t OnSkillJoystickUpRVA   = 0x65530D0; // SkillUILogic::OnSkillJoystickUp()
        inline constexpr uintptr_t OnCastSkillRVA         = 0x6554EEC; // SkillUILogic::OnCastSkill()
    }

    // Internal Minimap UI (UIMainBattleMiniMapCtrl & Unity RectTransform, verified live on FY233291004F)
    namespace Minimap {
        inline constexpr uintptr_t MiniMapCtrlTypeInfo       = 0xE9FBC40; // UIMainBattleMiniMapCtrl_TypeInfo
        inline constexpr ptrdiff_t NormalMiniMapStaticOff    = 0x18;      // static_fields + 0x18 -> NormalMiniMapInstance
        inline constexpr ptrdiff_t MapRectTransformOff       = 0x1F0;     // Minimap Texture RectTransform*
        inline constexpr ptrdiff_t MapRawImageOff            = 0x218;     // Minimap RawImage* (Graphic)
        inline constexpr uintptr_t GraphicGetCanvasRVA       = 0x71CE4D4; // UnityEngine.UI.Graphic::get_canvas()
        inline constexpr uintptr_t CanvasGetWorldCameraRVA   = 0x69B3A60; // UnityEngine.Canvas::get_worldCamera()
        inline constexpr uintptr_t RectTransGetWorldCorners  = 0x70E1A64; // UnityEngine.RectTransform::GetWorldCorners(Vector3[])
        inline constexpr uintptr_t RectUtilWorldToScreenPt   = 0x69B2198; // UnityEngine.RectTransformUtility::WorldToScreenPoint(Camera, Vector3)
        inline constexpr int kCampRed                        = 2;         // BattleCamp::RED
    }

    // Unity 120Hz Frame Rate & VSync (verified in dump.cs)
    namespace Perf {
        inline constexpr uintptr_t SetTargetFrameRateRVA     = 0x738DEE8; // Application::set_targetFrameRate(int)
        inline constexpr uintptr_t SetVSyncCountRVA        = 0x73A001C; // QualitySettings::set_vSyncCount(int)
    }

    // Safety limits
    inline constexpr int kMaxHeroes = 24;
    inline constexpr int kMaxUnits  = 256;

} // namespace Offsets
