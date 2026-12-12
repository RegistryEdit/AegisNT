#pragma once

#include <windows.h>
#include <dwmapi.h>

namespace Platform {

// 独立对话框保留系统标题栏，由 DWM 把材质延伸到客户区。
inline bool ApplyDialogBackdrop(HWND Window, int Material, bool Dark) {
  const BOOL DarkTitle = Dark;
  DwmSetWindowAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE,
                        &DarkTitle, sizeof(DarkTitle));
  DWM_SYSTEMBACKDROP_TYPE Type = Material == 1 ? DWMSBT_TABBEDWINDOW :
      Material == 2 ? DWMSBT_TRANSIENTWINDOW : DWMSBT_NONE;
  const MARGINS Margins = Material == 1 || Material == 2 ? MARGINS{-1, -1, -1, -1}
                                                         : MARGINS{};
  const HRESULT Frame = DwmExtendFrameIntoClientArea(Window, &Margins);
  HRESULT Backdrop = DwmSetWindowAttribute(Window, DWMWA_SYSTEMBACKDROP_TYPE, &Type, sizeof(Type));
  if (FAILED(Backdrop) && Material == 1) {
    Type = DWMSBT_MAINWINDOW;
    Backdrop = DwmSetWindowAttribute(Window, DWMWA_SYSTEMBACKDROP_TYPE, &Type, sizeof(Type));
  }
  if (FAILED(Backdrop)) {
    // Windows 11 21H2 的云母只有布尔开关；切走材质时也须清除它。
    constexpr DWORD LegacyMicaEffect = 1029;
    const BOOL Mica = Material == 1;
    const HRESULT Legacy = DwmSetWindowAttribute(Window, LegacyMicaEffect, &Mica, sizeof(Mica));
    if (Mica)
      Backdrop = Legacy;
  }
  return SUCCEEDED(Frame) && SUCCEEDED(Backdrop);
}

// 系统合成器模糊窗口背后的实时内容；Qt/OpenGL 仅绘制透明薄膜。
inline bool ApplyLiquidGlassBackdrop(HWND Window, bool Dark, bool Enabled) {
  if (!Window)
    return false;
  struct AccentPolicy {
    int State;
    int Flags;
    DWORD GradientColor;
    int Animation;
  };
  struct CompositionData {
    int Attribute;
    void *Data;
    SIZE_T Size;
  };
  using SetComposition = BOOL(WINAPI *)(HWND, CompositionData *);
  const auto SetAttribute = reinterpret_cast<SetComposition>(
      GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
  if (!SetAttribute)
    return false;
  // 让 ZZKEEP0002940000ZZ 只模糊桌面，明暗染色留给 ZZKEEP0002940001ZZ，避免 Acrylic 亮度遮罩压平背景。
  AccentPolicy Policy{Enabled ? 3 : 0, 0, 0, 0};
  CompositionData Data{19, &Policy, sizeof(Policy)};
  if (SetAttribute(Window, &Data))
    return true;
  if (!Enabled)
    return false;
  Policy = {4, 2, Dark ? DWORD(0x30181113) : DWORD(0x24F4F1EF), 0};
  return SetAttribute(Window, &Data) != FALSE;
}

} // 命名空间 Platform
