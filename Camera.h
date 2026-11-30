#pragma once
#include "Math.h"
#include <cstdint>

namespace Camera {

void Init(uintptr_t unityBase, uintptr_t il2cppBase);
uintptr_t GetNativeMainCamera();
void UpdateViewProjOnGameThread();
bool GetCachedViewProj(Math::Matrix4x4& outVP);
void PreUpdateRestore();
void Update();

} // namespace Camera
