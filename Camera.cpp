#include "Camera.h"
#include "Offsets.h"
#include "Config.h"
#include <sys/mman.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <mutex>

namespace Camera {

namespace {

uintptr_t s_UnityBase = 0;
uintptr_t s_Il2CppBase = 0;
uintptr_t s_LastCamCtrl = 0;
uintptr_t s_CachedMainCam = 0;
int s_CamCacheAge = 0;
bool s_HasOriginalPos = false;
Math::Vector3 s_PreZoomPos{};
uintptr_t s_PreZoomTrans = 0;
bool s_HasPreZoomPos = false;
bool s_WasZoomed = false;

std::mutex s_VpMutex;
Math::Matrix4x4 s_CachedVP{};
bool s_HasCachedVP = false;
std::chrono::steady_clock::time_point s_LastVpTime{};

inline bool IsValidPtr(uintptr_t addr) {
    const uintptr_t untagged = addr & 0x00FFFFFFFFFFFFFFULL;
    return untagged >= 0x100000ULL && untagged < 0x00007FFFFFFFFFFFULL;
}

inline bool IsPageMapped(uintptr_t addr) {
    if (!IsValidPtr(addr)) return false;
    unsigned char vec = 0;
    const uintptr_t page = (addr & 0x00FFFFFFFFFFFFFFULL) & ~0xFFFULL;
    return mincore(reinterpret_cast<void*>(page), 4096, &vec) == 0;
}

template <typename T>
inline T ReadMem(uintptr_t addr) {
    if (!IsPageMapped(addr)) return T{};
    T val{};
    std::memcpy(&val, reinterpret_cast<const void*>(addr), sizeof(T));
    return val;
}

template <typename T>
inline void WriteMem(uintptr_t addr, const T& val) {
    if (!IsValidPtr(addr)) return;
    std::memcpy(reinterpret_cast<void*>(addr), &val, sizeof(T));
}

inline uint32_t WangHash(uint32_t w8) {
    uint32_t w13 = w8 + (w8 << 12);
    uint32_t w9  = w13 + 0x7ED55D16u;
    w9 ^= (w9 >> 19);
    w9 ^= 0xC761C23Cu;
    w9 += (w9 << 5);
    uint32_t w10 = w9 + 0xE9F8CC1Du;
    uint32_t w11 = 0xACCF6200u + (w9 << 9);
    w10 ^= w11;
    w10 += (w10 << 3);
    w10 += 0xFD7046C5u;
    w11 = w10 ^ (w10 >> 16);
    w11 ^= 0xB55A4F09u;
    return w11;
}

uintptr_t GetCameraController() {
    if (!IsValidPtr(s_Il2CppBase)) return 0;
    const uintptr_t fevisiKlass = ReadMem<uintptr_t>(s_Il2CppBase + Offsets::EntityManager::FEVisiTypeInfo);
    if (!IsValidPtr(fevisiKlass)) return 0;
    const uintptr_t fevisiStat = ReadMem<uintptr_t>(fevisiKlass + Offsets::EntityManager::KlassStaticFields);
    if (!IsValidPtr(fevisiStat)) return 0;
    const uintptr_t myHeroVisi = ReadMem<uintptr_t>(fevisiStat + Offsets::EntityManager::MyHeroVisi);
    if (!IsValidPtr(myHeroVisi)) return 0;
    return ReadMem<uintptr_t>(myHeroVisi + Offsets::Camera::HeroVisiCamController);
}

} // namespace

void Init(uintptr_t unityBase, uintptr_t il2cppBase) {
    s_UnityBase = unityBase;
    s_Il2CppBase = il2cppBase;
}

uintptr_t GetNativeMainCamera() {
    if (!IsValidPtr(s_UnityBase)) return 0;

    if (IsValidPtr(s_CachedMainCam) && ++s_CamCacheAge < 60) {
        if (ReadMem<uint8_t>(s_CachedMainCam + Offsets::Camera::NativeEnabled) == 1) {
            return s_CachedMainCam;
        }
    }
    s_CamCacheAge = 0;

    const uintptr_t tagMgr = ReadMem<uintptr_t>(s_UnityBase + Offsets::Camera::TagManagerPtr);
    if (!IsValidPtr(tagMgr)) return 0;

    const uintptr_t arr  = ReadMem<uintptr_t>(tagMgr + Offsets::Camera::TagManagerArray);
    const uint32_t mask  = ReadMem<uint32_t>(tagMgr + Offsets::Camera::TagManagerMask);
    if (!IsValidPtr(arr) || mask == 0) return 0;

    const uint32_t bucketOff = (WangHash(5u) & mask) * 3u;
    uintptr_t listHead = 0;

    if (ReadMem<int32_t>(arr + bucketOff + 8) == 5) {
        listHead = ReadMem<uintptr_t>(arr + bucketOff + 16);
    } else {
        const uint32_t maxBytes = (mask + 8u) * 3u;
        for (uint32_t off = 0; off + 24u <= maxBytes; off += 24u) {
            if (ReadMem<int32_t>(arr + off + 8) == 5) {
                listHead = ReadMem<uintptr_t>(arr + off + 16);
                break;
            }
        }
    }
    if (!IsValidPtr(listHead)) return 0;

    uintptr_t node = ReadMem<uintptr_t>(listHead + 8);
    for (int guard = 0; guard < 16 && IsValidPtr(node) && node != listHead; ++guard) {
        const uintptr_t go = ReadMem<uintptr_t>(node + 16);
        if (IsValidPtr(go)) {
            const uintptr_t compArr = ReadMem<uintptr_t>(go + Offsets::Camera::GameObjectCompArr);
            const uint32_t compCnt  = ReadMem<uint32_t>(go + Offsets::Camera::GameObjectCompCount);
            if (IsValidPtr(compArr) && compCnt > 1 && compCnt < 32) {
                for (uint32_t i = 0; i < compCnt; ++i) {
                    const uintptr_t comp = ReadMem<uintptr_t>(compArr + i * 16u + 8u);
                    if (!IsValidPtr(comp)) continue;
                    const uint8_t enabled = ReadMem<uint8_t>(comp + Offsets::Camera::NativeEnabled);
                    const float fov = ReadMem<float>(comp + Offsets::Camera::NativeFieldOfView);
                    if (enabled == 1 && std::isfinite(fov) && fov >= 10.0f && fov <= 150.0f) {
                        s_CachedMainCam = comp;
                        return comp;
                    }
                }
            }
        }
        node = ReadMem<uintptr_t>(node + 8);
    }
    return 0;
}

void UpdateViewProjOnGameThread() {
#if defined(__aarch64__)
    if (!IsValidPtr(s_Il2CppBase)) return;
    const auto now = std::chrono::steady_clock::now();
    if (std::chrono::duration_cast<std::chrono::milliseconds>(now - s_LastVpTime).count() < 4) {
        return;
    }
    s_LastVpTime = now;

    uintptr_t managedCam = 0;
    const uintptr_t camCtrl = GetCameraController();
    if (IsValidPtr(camCtrl)) {
        managedCam = ReadMem<uintptr_t>(camCtrl + Offsets::Camera::CamCtrlBattleCamera);
    }
    if (!IsValidPtr(managedCam)) {
        using FnGetMain = uintptr_t (*)();
        auto fnMain = reinterpret_cast<FnGetMain>(s_Il2CppBase + Offsets::Camera::GetMain);
        managedCam = fnMain ? fnMain() : 0;
    }
    if (!IsValidPtr(managedCam)) return;

    using FnGetMat = Math::Matrix4x4 (*)(uintptr_t);
    auto fnWorldToCam = reinterpret_cast<FnGetMat>(s_Il2CppBase + Offsets::Camera::GetWorldToCameraMatrix);
    auto fnProj       = reinterpret_cast<FnGetMat>(s_Il2CppBase + Offsets::Camera::GetProjectionMatrix);
    if (!fnWorldToCam || !fnProj) return;

    const Math::Matrix4x4 worldToCam = fnWorldToCam(managedCam);
    const Math::Matrix4x4 proj       = fnProj(managedCam);
    const Math::Matrix4x4 vp         = Math::Matrix4x4::Multiply(proj, worldToCam);
    if (vp.IsFinite()) {
        std::lock_guard<std::mutex> lock(s_VpMutex);
        s_CachedVP = vp;
        s_HasCachedVP = true;
    }
#endif
}

bool GetCachedViewProj(Math::Matrix4x4& outVP) {
    std::lock_guard<std::mutex> lock(s_VpMutex);
    if (!s_HasCachedVP) return false;
    outVP = s_CachedVP;
    return true;
}

void PreUpdateRestore() {
#if defined(__aarch64__)
    if (!IsValidPtr(s_Il2CppBase) || !s_HasPreZoomPos || !IsValidPtr(s_PreZoomTrans)) return;
    using FnSetVec3 = void (*)(uintptr_t, Math::Vector3);
    auto fnSetPos = reinterpret_cast<FnSetVec3>(s_Il2CppBase + Offsets::Camera::TransformSetPosRVA);
    if (fnSetPos && s_PreZoomPos.IsFinite()) {
        fnSetPos(s_PreZoomTrans, s_PreZoomPos);
    }
    s_HasPreZoomPos = false;
#endif
}

void Update() {
#if defined(__aarch64__)
    if (!IsValidPtr(s_Il2CppBase)) return;
    const uintptr_t camCtrl = GetCameraController();
    if (!IsValidPtr(camCtrl)) return;

    // Never freeze camera with onlyUseInitCameraLocalPos
    WriteMem<uint8_t>(camCtrl + Offsets::Camera::CamCtrlOnlyUseInitPos, 0);

    if (!g_Config.cameraZoomEnabled) {
        s_WasZoomed = false;
        s_HasPreZoomPos = false;
        return;
    }

    const uintptr_t camTrans = ReadMem<uintptr_t>(camCtrl + Offsets::Camera::CamCtrlCameraTransform);
    if (!IsValidPtr(camTrans)) return;

    using FnGetVec3 = Math::Vector3 (*)(uintptr_t);
    using FnSetVec3 = void (*)(uintptr_t, Math::Vector3);
    auto fnGetPos = reinterpret_cast<FnGetVec3>(s_Il2CppBase + Offsets::Camera::TransformGetPosRVA);
    auto fnSetPos = reinterpret_cast<FnSetVec3>(s_Il2CppBase + Offsets::Camera::TransformSetPosRVA);
    auto fnGetFwd = reinterpret_cast<FnGetVec3>(s_Il2CppBase + Offsets::Camera::TransformGetForwardRVA);
    if (!fnGetPos || !fnSetPos || !fnGetFwd) return;

    const Math::Vector3 pos = fnGetPos(camTrans);
    const Math::Vector3 fwd = fnGetFwd(camTrans);
    if (!pos.IsFinite() || !fwd.IsFinite()) return;

    s_PreZoomPos = pos;
    s_PreZoomTrans = camTrans;
    s_HasPreZoomPos = true;

    const float factor = std::clamp(g_Config.cameraZoomFactor, 1.0f, 2.5f);
    const float pullBack = (factor - 1.0f) * 19.5f;
    if (pullBack > 0.01f) {
        const Math::Vector3 zoomedPos{
            pos.x - fwd.x * pullBack,
            pos.y - fwd.y * pullBack,
            pos.z - fwd.z * pullBack
        };
        if (zoomedPos.IsFinite()) {
            fnSetPos(camTrans, zoomedPos);
        }
    }
    s_WasZoomed = true;
#endif
}

} // namespace Camera
