#pragma once
#include <cstdint>

namespace ESP {

void Init(uintptr_t il2cppBase, uintptr_t engineBase);
void UpdateMinimapRectOnGameThread();
void Render();

} // namespace ESP
