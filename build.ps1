$ErrorActionPreference = "Stop"
$ndkClang = "C:\ndk\android-ndk-r27c\toolchains\llvm\prebuilt\windows-x86_64\bin\aarch64-linux-android24-clang++.cmd"
$root = $PSScriptRoot
$imgui = Join-Path $root "third_party\imgui"
$hook  = Join-Path $root "third_party\And64InlineHook"

$sources = @(
    (Join-Path $root "main.cpp"),
    (Join-Path $root "Menu.cpp"),
    (Join-Path $root "ESP.cpp"),
    (Join-Path $root "Camera.cpp"),
    (Join-Path $root "KalistaAutoE.cpp"),
    (Join-Path $root "NidaleeCombo.cpp"),
    (Join-Path $imgui "imgui.cpp"),
    (Join-Path $imgui "imgui_draw.cpp"),
    (Join-Path $imgui "imgui_tables.cpp"),
    (Join-Path $imgui "imgui_widgets.cpp"),
    (Join-Path $imgui "backends\imgui_impl_opengl3.cpp"),
    (Join-Path $hook "And64InlineHook.cpp")
)

$outSo = Join-Path $root "libwroverlay.so"
& $ndkClang `
    -std=c++20 -O2 -shared -fPIC `
    -DIMGUI_IMPL_OPENGL_ES3 `
    -iquote "$root" `
    -I"$imgui" `
    -I"$imgui\backends" `
    -I"$hook" `
    $sources `
    -lEGL -lGLESv3 -landroid -llog -ldl -static-libstdc++ `
    -o $outSo

if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
Write-Host "Built:" $outSo
Get-Item $outSo | Select-Object Name, Length
