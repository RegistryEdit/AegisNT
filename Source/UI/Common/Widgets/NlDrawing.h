// NEVERLOSE v3 / CS2 灵感绘图基元、主题调色板、运动引擎、
// 和逻辑像素中的自定义控件。
#pragma once

#include "imgui.h"
#ifdef IMGUI_ENABLE_TEST_ENGINE
#include "imgui_internal.h"
#endif
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <initializer_list>

namespace AegisNT::NlDrawing {

// 由工作区及其 Qt 模型视图共享。状态生活在活跃状态
// ImGui 上下文，因此岛框架无法推进工作区转换。
struct ViewPreferences {
  bool Motion = true, Stripes = true, RowLines = true;
  bool TableHeaders = true, CellTooltips = true, RowHover = true;
  bool ShowDescriptions = true;
  int Density = 1;
  float Duration = .18f;
  float CardRadius = 12.f;
  int SectionPage = -1, SectionCommandPage = -1, SectionCommand = 0;
  bool ExpandSections = true;
};
inline ViewPreferences Preferences;
inline bool ActiveMotion = false;
inline void BeginMotionFrame() { ActiveMotion = false; }
inline bool HasActiveMotion() { return ActiveMotion; }


namespace Palette {
// 中性石墨表面和官方菜单插图中的蓝色调。
constexpr ImU32 SidebarTop = IM_COL32(18, 21, 27, 255);
constexpr ImU32 SidebarBottom = IM_COL32(15, 18, 24, 255);
constexpr ImU32 Toolbar = IM_COL32(20, 23, 29, 255);
constexpr ImU32 Background = IM_COL32(22, 25, 31, 255);
constexpr ImU32 Panel = IM_COL32(27, 30, 37, 255);
constexpr ImU32 CardHeader = IM_COL32(30, 34, 42, 255);
constexpr ImU32 Elevated = IM_COL32(34, 38, 47, 255);
constexpr ImU32 Line = IM_COL32(44, 49, 60, 255);
constexpr ImU32 LineBright = IM_COL32(64, 69, 80, 255);
constexpr ImU32 Field = IM_COL32(21, 24, 30, 255);
constexpr ImU32 FieldHover = IM_COL32(37, 43, 53, 255);
constexpr ImU32 Active = IM_COL32(38, 47, 61, 255);
constexpr ImU32 TableBody = IM_COL32(24, 27, 33, 255);
constexpr ImU32 TableStripe = IM_COL32(28, 32, 39, 255);
constexpr ImU32 TableHeader = IM_COL32(33, 38, 47, 255);
constexpr ImU32 TableSelection = IM_COL32(43, 62, 82, 255);
constexpr ImU32 TableSelectionEdge = IM_COL32(79, 131, 176, 255);
constexpr ImU32 MenuBackground = IM_COL32(27, 29, 34, 255);
constexpr ImU32 MenuHover = IM_COL32(44, 49, 59, 255);
constexpr ImU32 MenuBorder = IM_COL32(66, 71, 82, 255);
inline ImU32 Blue = IM_COL32(76, 124, 255, 255);
inline ImU32 BlueDeep = IM_COL32(54, 88, 191, 255);
inline ImU32 BlueSoft = IM_COL32(76, 124, 255, 38);
inline ImU32 BlueGlow = IM_COL32(76, 124, 255, 78);
inline ImU32 LightBlue = IM_COL32(158, 184, 255, 255);
constexpr ImU32 FolderCyan = IM_COL32(64, 182, 255, 255);
constexpr ImU32 Text = IM_COL32(232, 236, 244, 255);
constexpr ImU32 Muted = IM_COL32(167, 177, 194, 255);
constexpr ImU32 Dim = IM_COL32(120, 134, 154, 255);
constexpr ImU32 Danger = IM_COL32(235, 77, 75, 255);
} // namespace Palette

inline float EaseOutCubic(float T) {
  T = std::clamp(T, 0.f, 1.f);
  const float Inv = 1.f - T;
  return 1.f - Inv * Inv * Inv;
}

inline ImU32 WithAlpha(ImU32 Color, float Factor) {
  Factor = std::clamp(Factor, 0.f, 1.f);
  const ImU32 Alpha = (Color >> IM_COL32_A_SHIFT) & 0xFFu;
  return (Color & ~IM_COL32_A_MASK) |
         (ImU32(std::round(Alpha * Factor)) << IM_COL32_A_SHIFT);
}

inline ImU32 Modulate(ImU32 Color, float ExtraAlpha = 1.f) {
  const float Global = ImGui::GetCurrentContext() ? ImGui::GetStyle().Alpha : 1.f;
  return WithAlpha(Color, Global * ExtraAlpha);
}

inline ImU32 Mix(ImU32 A, ImU32 B, float T) {
  T = std::clamp(T, 0.f, 1.f);
  auto X = ImGui::ColorConvertU32ToFloat4(A),
       Y = ImGui::ColorConvertU32ToFloat4(B);
  return ImGui::ColorConvertFloat4ToU32({X.x + (Y.x - X.x) * T,
                                         X.y + (Y.y - X.y) * T,
                                         X.z + (Y.z - X.z) * T,
                                         X.w + (Y.w - X.w) * T});
}

inline float AnimateIn(ImGuiStorage *State, ImGuiID Key, float Target,
                       float Speed = 6.f) {
  if (!State)
    return Target;
  float Value = State->GetFloat(Key, Target);
  if (!Preferences.Motion) {
    Value = Target;
  } else {
    const float Duration = std::max(0.05f, Preferences.Duration);
    const float Dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
    Value += (Target - Value) * (1.f - std::exp(-Dt * Speed / Duration));
  }
  if (std::abs(Target - Value) < .001f)
    Value = Target;
  if (std::abs(Target - Value) >= .001f) ActiveMotion = true;
  State->SetFloat(Key, Value);
  return Value;
}

inline float Animate(ImGuiID Key, float Target, float Speed = 6.f) {
  return AnimateIn(ImGui::GetStateStorage(), Key, Target, Speed);
}

inline float ScaleFontSize(float Size) {
  return Size * (ImGui::GetCurrentContext()
                     ? ImGui::GetStyle().FontScaleMain
                     : 1.0f);
}

// 跟踪离散路由/选项卡令牌更改并返回 0->1 缓和过渡。
inline float StepTransition(ImGuiID Key, int Token) {
  auto *State = ImGui::GetStateStorage();
  const ImGuiID TokenKey = Key ^ 0x7A319u;
  const int Previous = State->GetInt(TokenKey, -999999);
  float Progress = State->GetFloat(Key, 1.f);
  if (Previous == -999999) {
    State->SetInt(TokenKey, Token);
    State->SetFloat(Key, 1.f);
    return 1.f;
  }
  if (Previous != Token) {
    State->SetInt(TokenKey, Token);
    Progress = Preferences.Motion ? 0.f : 1.f;
  } else if (Progress < 1.f) {
    if (!Preferences.Motion) {
      Progress = 1.f;
    } else {
      const float Dt = std::clamp(ImGui::GetIO().DeltaTime, 0.001f, 0.05f);
      Progress = std::min(1.f, Progress + Dt / std::max(0.06f, Preferences.Duration));
    }
  }
  if (Progress < 1.f) ActiveMotion = true;
  State->SetFloat(Key, Progress);
  return EaseOutCubic(Progress);
}

inline const char *VisibleTextEnd(const char *Text) {
  if (!Text)
    return "";
  const char *P = Text;
  while (*P) {
    if (P[0] == '#' && P[1] == '#')
      break;
    ++P;
  }
  return P;
}

inline void FittedText(ImDrawList *Draw, ImVec2 Position, float Width,
                       ImU32 Color, const char *Text) {
  if (Width <= 0 || !Text || !*Text)
    return;
  Color = Modulate(Color);
  const char *RawEnd = VisibleTextEnd(Text);
  const float Size = ImGui::GetFontSize();
  if (ImGui::CalcTextSize(Text, RawEnd).x <= Width) {
    Draw->AddText(Position, Color, Text, RawEnd);
    return;
  }
  const float Dots = ImGui::CalcTextSize("...").x;
  if (Width < Dots)
    return;
  const char *End = Text;
  const auto Extent =
      ImGui::GetFont()->CalcTextSizeA(Size, Width - Dots, 0, Text, RawEnd, &End);
  Draw->AddText(Position, Color, Text, End);
  Draw->AddText({Position.x + Extent.x, Position.y}, Color, "...");
}

enum class Icon {
  None,
  Target,
  Ghost,
  Mouse,
  Person,
  World,
  Tool,
  Code,
  Save,
  Search,
  Close,
  Crosshair,
  Layers,
  Bolt,
  Shield,
  Eye,
  Sliders,
  Check,
  Chevron,
  Folder,
  Document,
  Drive,
  Copy,
  Pause,
  Play,
  Swap,
  EyeOff,
  Warning,
  Refresh,
  Trash,
  Export,
  Info
};

struct Canvas {
  ImVec2 Origin;
  float Scale;
  ImDrawList *DrawList = ImGui::GetWindowDrawList();
  ImVec2 ToScreen(float X, float Y) const {
    return {Origin.x + X * Scale, Origin.y + Y * Scale};
  }
  void FillRect(float X, float Y, float Width, float Height, ImU32 FillColor,
                float Radius = 0, ImDrawFlags Flags = 0) const {
    DrawList->AddRectFilled(ToScreen(X, Y), ToScreen(X + Width, Y + Height),
                            Modulate(FillColor), Radius * Scale, Flags);
  }
  void FillGradientV(float X, float Y, float Width, float Height, ImU32 TopColor,
                     ImU32 BottomColor) const {
    const ImU32 T = Modulate(TopColor), B = Modulate(BottomColor);
    DrawList->AddRectFilledMultiColor(ToScreen(X, Y),
                                      ToScreen(X + Width, Y + Height), T, T, B,
                                      B);
  }
  void DrawBorder(float X, float Y, float Width, float Height, ImU32 Color,
                  float Radius = 0, float Thickness = 1.f) const {
    DrawList->AddRect(ToScreen(X, Y), ToScreen(X + Width, Y + Height),
                      Modulate(Color), Radius * Scale, 0, Thickness * Scale);
  }
  void DrawLine(float X, float Y, float EndX, float EndY, ImU32 Color,
                float Thickness = 1) const {
    DrawList->AddLine(ToScreen(X, Y), ToScreen(EndX, EndY), Modulate(Color),
                      Thickness * Scale);
  }
  void FillCircle(float X, float Y, float Radius, ImU32 FillColor) const {
    DrawList->AddCircleFilled(ToScreen(X, Y), Radius * Scale,
                              Modulate(FillColor), 24);
  }
  void DrawLabel(float Size, float X, float CenterY, ImU32 Color,
                 const char *Label, ImFont *Font = nullptr) const {
    if (!Label || !*Label)
      return;
    Size = ScaleFontSize(Size);
    auto Position = ToScreen(X, CenterY);
    Position.y = std::round(Position.y - Size * .5f);
    DrawList->AddText(Font ? Font : ImGui::GetFont(), Size, Position,
                      Modulate(Color), Label, VisibleTextEnd(Label));
  }
  bool HitArea(const char *Id, float X, float Y, float Width,
               float Height) const {
    if (Width <= 0 || Height <= 0)
      return false;
    ImGui::SetCursorScreenPos(ToScreen(X, Y));
    const bool Pressed = ImGui::InvisibleButton(
        Id, {Width * Scale, Height * Scale}, ImGuiButtonFlags_EnableNav);
    if (ImGui::IsItemHovered())
      ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    return Pressed;
  }
  void DrawChevron(float X, float Y, float Size, ImU32 Color,
                   float OpenAmount) const {
    const float Angle = OpenAmount * 3.14159265f;
    const float Cosine = std::cos(Angle), Sine = std::sin(Angle);
    const ImVec2 Corners[] = {{-.26f, -.13f}, {0.f, .14f}, {.26f, -.13f}};
    for (ImVec2 Corner : Corners) {
      const float LocalX = Corner.x * Cosine - Corner.y * Sine;
      const float LocalY = Corner.x * Sine + Corner.y * Cosine;
      DrawList->PathLineTo(
          ToScreen(X + (.5f + LocalX) * Size, Y + (.5f + LocalY) * Size));
    }
    DrawList->PathStroke(Modulate(Color), 0, 1.5f * Size / 16.f * Scale);
  }
  void DrawIconGlyph(Icon Id, float X, float Y, float Size, ImU32 Color) const {
    Color = Modulate(Color);
    const float Unit = Size / 16.0f;
    auto IconPoint = [&](float LocalX, float LocalY) {
      return ToScreen(X + LocalX * Unit, Y + LocalY * Unit);
    };
    auto Stroke = [&](std::initializer_list<ImVec2> Vertices,
                      bool Closed = false) {
      for (auto Vertex : Vertices)
        DrawList->PathLineTo(IconPoint(Vertex.x, Vertex.y));
      DrawList->PathStroke(Color, Closed ? ImDrawFlags_Closed : 0,
                           1.4f * Unit * Scale);
    };
    auto Ring = [&](float LocalX, float LocalY, float Radius) {
      DrawList->AddCircle(IconPoint(LocalX, LocalY), Radius * Unit * Scale,
                          Color, 20, 1.4f * Unit * Scale);
    };
    auto Dot = [&](float LocalX, float LocalY, float Radius) {
      DrawList->AddCircleFilled(IconPoint(LocalX, LocalY),
                                Radius * Unit * Scale, Color, 12);
    };
    switch (Id) {
    case Icon::None:
      break;
    case Icon::Copy:
      Stroke({{5.5f, 10.5f}, {5.5f, 2}, {14, 2}, {14, 10.5f}}, true);
      Stroke({{3.5f, 5.5f}, {2, 5.5f}, {2, 14}, {10.5f, 14}, {10.5f, 12.5f}});
      break;
    case Icon::Pause:
      Stroke({{2.5f, 2}, {5.5f, 2}, {5.5f, 14}, {2.5f, 14}}, true);
      Stroke({{10.5f, 2}, {13.5f, 2}, {13.5f, 14}, {10.5f, 14}}, true);
      break;
    case Icon::Play:
      Stroke({{3, 1.5f}, {14, 8}, {3, 14.5f}}, true);
      break;
    case Icon::Swap:
      Stroke({{2, 5}, {13.5f, 5}, {10, 1.5f}});
      Stroke({{14, 11}, {2.5f, 11}, {6, 14.5f}});
      break;
    case Icon::EyeOff:
      Stroke({{1.2f, 8}, {4.2f, 4.5f}, {8, 3.1f}, {11.8f, 4.5f}, {14.8f, 8}, {12.6f, 10.5f}});
      Stroke({{3.4f, 10.5f}, {8, 12.9f}, {10, 12.3f}});
      Stroke({{1.5f, 1.5f}, {14.5f, 14.5f}});
      break;
    case Icon::Warning:
      Stroke({{8, 2}, {2, 14}, {14, 14}}, true);
      Stroke({{8, 6}, {8, 9}});
      Dot(8, 11.6f, .6f);
      break;
    case Icon::Refresh:
      Stroke({{13.5f, 5.5f}, {11, 2.5f}, {6, 2}, {2.5f, 5}, {2, 9.5f}, {5, 13.5f}, {10, 14}, {13.5f, 11}});
      Stroke({{13.5f, 1.5f}, {13.5f, 5.5f}, {9.5f, 5.5f}});
      break;
    case Icon::Trash:
      Stroke({{2, 4}, {14, 4}});
      Stroke({{5.5f, 4}, {5.5f, 1.5f}, {10.5f, 1.5f}, {10.5f, 4}});
      Stroke({{3.5f, 4}, {4, 14.5f}, {12, 14.5f}, {12.5f, 4}});
      Stroke({{6.5f, 7}, {6.5f, 11.5f}});
      Stroke({{9.5f, 7}, {9.5f, 11.5f}});
      break;
    case Icon::Export:
      Stroke({{8, 10.5f}, {8, 1.5f}});
      Stroke({{4.5f, 5}, {8, 1.5f}, {11.5f, 5}});
      Stroke({{2, 9.5f}, {2, 14.5f}, {14, 14.5f}, {14, 9.5f}});
      break;
    case Icon::Info:
      Ring(8, 8, 6.5f);
      Dot(8, 4.5f, .7f);
      Stroke({{7, 7}, {8, 7}, {8, 11.5f}});
      Stroke({{6.5f, 11.5f}, {9.5f, 11.5f}});
      break;
    case Icon::Folder:
      DrawList->AddRectFilled(IconPoint(1.2f, 4.5f), IconPoint(14.8f, 13.8f),
                              Modulate(Color, .16f), 1.8f * Unit * Scale);
      Stroke({{1.2f, 4.5f},
              {6.2f, 4.5f},
              {7.8f, 6.2f},
              {14.8f, 6.2f},
              {14.2f, 13.8f},
              {1.2f, 13.8f}},
             true);
      Stroke({{1.2f, 5.5f},
              {1.2f, 3.f},
              {6.f, 3.f},
              {7.6f, 4.5f},
              {13.8f, 4.5f},
              {13.8f, 6.2f}});
      break;
    case Icon::Document:
      Stroke({{3, 1.2f}, {10.2f, 1.2f}, {13.8f, 4.8f}, {13.8f, 14.8f}, {3, 14.8f}},
             true);
      Stroke({{10.2f, 1.2f}, {10.2f, 4.8f}, {13.8f, 4.8f}});
      Stroke({{5.6f, 8.2f}, {11.2f, 8.2f}});
      Stroke({{5.6f, 11.2f}, {9.8f, 11.2f}});
      break;
    case Icon::Drive:
      Stroke({{2.5f, 2.5f},
              {13.5f, 2.5f},
              {14.8f, 9.8f},
              {14.8f, 13.8f},
              {1.2f, 13.8f},
              {1.2f, 9.8f}},
             true);
      Stroke({{1.2f, 9.8f}, {14.8f, 9.8f}});
      Dot(11.8f, 11.8f, .85f);
      break;
    case Icon::Target:
    case Icon::Crosshair:
      Ring(8, 8, 5.2f);
      Stroke({{8, 0.8f}, {8, 4.8f}});
      Stroke({{8, 11.2f}, {8, 15.2f}});
      Stroke({{0.8f, 8}, {4.8f, 8}});
      Stroke({{11.2f, 8}, {15.2f, 8}});
      if (Id == Icon::Target)
        Dot(8, 8, 1.4f);
      break;
    case Icon::Ghost:
      Stroke({{2.5f, 14},
              {2.5f, 7},
              {3.2f, 4},
              {5.7f, 2},
              {8, 1.5f},
              {10.8f, 2.3f},
              {13, 5},
              {13.5f, 7},
              {13.5f, 14},
              {10.7f, 12},
              {8, 14},
              {5.4f, 12}},
             true);
      Dot(6, 7.5f, 0.85f);
      Dot(10, 7.5f, 0.85f);
      break;
    case Icon::Mouse:
      DrawList->AddRect(IconPoint(3, 1.2f), IconPoint(13, 14.8f), Color,
                        5 * Unit * Scale, 0, 1.35f * Unit * Scale);
      Stroke({{3.3f, 6.8f}, {12.7f, 6.8f}});
      Stroke({{8, 1.2f}, {8, 6.8f}});
      break;
    case Icon::Person:
      Ring(8, 4.6f, 2.8f);
      Stroke({{2.2f, 14.4f},
              {2.7f, 11.8f},
              {4.2f, 9.9f},
              {6.2f, 9.3f},
              {9.8f, 9.3f},
              {11.8f, 9.9f},
              {13.3f, 11.8f},
              {13.8f, 14.4f}},
             true);
      break;
    case Icon::World:
      Stroke({{1.2f, 12.8f}, {14.8f, 12.8f}, {14.8f, 14.8f}, {1.2f, 14.8f}}, true);
      Stroke({{3, 10.8f}, {3, 4.8f}, {13, 4.8f}, {13, 10.8f}}, true);
      Stroke({{6, 4.8f}, {6, 2}, {10, 2}, {10, 4.8f}});
      break;
    case Icon::Tool:
      Stroke({{1.5f, 13},
              {8, 6.5f},
              {6, 4.5f},
              {9, 1.6f},
              {12.8f, 2.5f},
              {15, 5.5f},
              {13, 7.5f},
              {11, 5.5f},
              {3.5f, 15}},
             true);
      break;
    case Icon::Code:
      Stroke({{5, 4}, {1.2f, 8}, {5, 12}});
      Stroke({{11, 4}, {14.8f, 8}, {11, 12}});
      Stroke({{9.5f, 2.2f}, {6.5f, 13.8f}});
      break;
    case Icon::Save:
      Stroke({{2, 2}, {11.2f, 2}, {14, 4.8f}, {14, 14}, {2, 14}}, true);
      Stroke({{5, 2}, {5, 6}, {10, 6}, {10, 2}});
      Stroke({{5, 14}, {5, 9.2f}, {11, 9.2f}, {11, 14}});
      break;
    case Icon::Search:
      Ring(6.8f, 6.8f, 4.7f);
      Stroke({{10.3f, 10.3f}, {14.5f, 14.5f}});
      break;
    case Icon::Close:
      Stroke({{3.5f, 3.5f}, {12.5f, 12.5f}});
      Stroke({{12.5f, 3.5f}, {3.5f, 12.5f}});
      break;
    case Icon::Layers:
      Stroke({{1.2f, 5}, {8, 1.6f}, {14.8f, 5}, {8, 8.6f}}, true);
      Stroke({{1.4f, 8.5f}, {8, 11.9f}, {14.6f, 8.5f}});
      Stroke({{1.4f, 11.6f}, {8, 15}, {14.6f, 11.6f}});
      break;
    case Icon::Bolt:
      Stroke({{9.5f, 1.2f},
              {2.6f, 9.1f},
              {7.5f, 9.1f},
              {6.5f, 14.8f},
              {13.8f, 6.6f},
              {9, 6.6f}},
             true);
      break;
    case Icon::Shield:
      Stroke({{8, 1.2f},
              {13.8f, 3.4f},
              {13, 9.8f},
              {11, 12.8f},
              {8, 14.8f},
              {5, 12.8f},
              {3, 9.8f},
              {2.2f, 3.4f}},
             true);
      break;
    case Icon::Eye:
      Stroke({{1.2f, 8},
              {4.2f, 4.5f},
              {8, 3.1f},
              {11.8f, 4.5f},
              {14.8f, 8},
              {11.8f, 11.5f},
              {8, 12.9f},
              {4.2f, 11.5f}},
             true);
      Ring(8, 8, 2.4f);
      break;
    case Icon::Sliders:
      Stroke({{1.2f, 4.6f}, {14.8f, 4.6f}});
      Stroke({{1.2f, 11.4f}, {14.8f, 11.4f}});
      Dot(5.2f, 4.6f, 2.1f);
      Dot(10.8f, 11.4f, 2.1f);
      break;
    case Icon::Check:
      Stroke({{2.2f, 8.2f}, {6.3f, 12.2f}, {13.8f, 4.2f}});
      break;
    case Icon::Chevron:
      DrawChevron(X, Y, Size, Color, 0.f);
      break;
    }
  }
};

// 手写页面和 Qt 支持的部分的共享几何图形。
inline constexpr float SectionGap = 16.f;
inline constexpr float FormMaxWidth = 1180.f;
inline constexpr float FormColumnBreakpoint = 780.f;
inline float SectionHeaderHeight() { return ScaleFontSize(44.f); }

inline bool SectionIsOpen(ImGuiID Key) {
  auto *State = ImGui::GetStateStorage();
  bool Open = State->GetBool(Key, true);
  const ImGuiID CommandKey = Key ^ 0x718AD23u;
  if (Preferences.SectionCommandPage == Preferences.SectionPage &&
      State->GetInt(CommandKey, 0) != Preferences.SectionCommand) {
    Open = Preferences.ExpandSections;
    State->SetBool(Key, Open);
    State->SetInt(CommandKey, Preferences.SectionCommand);
  }
  return Open;
}

inline void SectionSurface(ImVec2 Start, float Width, float Height,
                           float Expansion, bool Hovered) {
  const float Header = SectionHeaderHeight();
  const float Radius = std::min(Preferences.CardRadius, Height * .5f);
  Canvas C{{0, 0}, 1};
  C.FillRect(Start.x, Start.y, Width, Height, Palette::Panel, Radius);
  C.FillRect(Start.x + 1, Start.y + 1, Width - 2, std::min(Header - 1, Height - 2),
      Mix(Palette::CardHeader, Palette::Elevated, Hovered ? .45f : 0.f),
      std::max(0.f, Radius - 1),
      Height > Header + 1 ? ImDrawFlags_RoundCornersTop : ImDrawFlags_RoundCornersAll);
  C.DrawBorder(Start.x, Start.y, Width, Height,
               Hovered ? Palette::LineBright : Palette::Line, Radius);
  if (Expansion > .01f)
    C.DrawLine(Start.x + 1, Start.y + Header, Start.x + Width - 1,
               Start.y + Header, WithAlpha(Palette::Line, Expansion));
}

inline void SectionCaption(ImVec2 Start, float Width, Icon Glyph,
                           const char *Title, bool Open, bool Hovered,
                           ImGuiID Key, int Count = -1) {
  const float Header = SectionHeaderHeight(), Center = Start.y + Header * .5f;
  Canvas C{{0, 0}, 1};
  C.FillRect(Start.x + 12, Center - 12, 24, 24, Palette::BlueSoft, 6);
  C.DrawIconGlyph(Glyph, Start.x + 17, Center - 7, 14, Palette::LightBlue);
  const float BadgeWidth = Count >= 0 ? 30.f : 0.f;
  FittedText(C.DrawList, {Start.x + 46, Center - ImGui::GetFontSize() * .5f},
             Width - 80 - BadgeWidth, Hovered ? Palette::Text : Mix(Palette::Text, Palette::Muted, .12f), Title);
  if (Count >= 0) {
    char Number[16]{};
    std::snprintf(Number, sizeof(Number), "%d", Count);
    const float Left = Start.x + Width - 59;
    C.FillRect(Left, Center - 10, 25, 20, Palette::Field, 5);
    const float Size = ImGui::CalcTextSize(Number).x;
    C.DrawLabel(11, Left + (25 - Size) * .5f, Center, Palette::Muted, Number);
  }
  C.DrawChevron(Start.x + Width - 25, Center - 6, 12,
      Hovered ? Palette::LightBlue : Palette::Muted,
      Animate(Key ^ 0x671u, Open ? 0.f : -.5f));
}

inline bool TabButton(const char *Id, const char *Label, bool Active,
                      ImVec2 Size) {
  const auto Start = ImGui::GetCursorScreenPos();
  const bool Hit = ImGui::InvisibleButton(Id, Size, ImGuiButtonFlags_EnableNav);
  const bool Hovered = ImGui::IsItemHovered();
  const float Amount = Animate(ImGui::GetItemID() ^ 0x32E1u,
                                Active ? 1.f : Hovered ? .4f : 0.f);
  Canvas C{{0, 0}, 1};
  if (Amount > .001f)
    C.FillRect(Start.x, Start.y, Size.x, Size.y,
               WithAlpha(Palette::BlueSoft, Amount), 5);
  if (Active)
    C.FillRect(Start.x + 12, Start.y + Size.y - 2, Size.x - 24, 2, Palette::Blue, 1);
  const float TextWidth = ImGui::CalcTextSize(Label).x;
  FittedText(C.DrawList, {Start.x + std::max(10.f, (Size.x - TextWidth) * .5f),
                        Start.y + (Size.y - ImGui::GetFontSize()) * .5f},
             Size.x - 20, Active ? Palette::LightBlue : Hovered ? Palette::Text : Palette::Muted, Label);
  if (Hovered) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  return Hit;
}

// 在导航和帐户界面中使用相同的双音文字标记。
inline void DrawWordmark(const Canvas &C, float X, float Y, float Size,
                         ImFont *Font = nullptr) {
  if (!Font) Font = ImGui::GetFont();
  const float Split = Font->CalcTextSizeA(ScaleFontSize(Size), 10000.f, 0,
                                          "NEVER").x;
  C.DrawLabel(Size, X, Y, Palette::Text, "NEVER", Font);
  C.DrawLabel(Size, X + Split, Y, Palette::Blue, "LOSE", Font);
  C.FillRect(X + Split, Y + Size * .72f, Size * 1.8f, 1.f,
             WithAlpha(Palette::Blue, .3f));
}

//用动画 NEVERLOSE 焦点和悬停发光来装饰最近提交的 InputText/InputScalar。
inline void DecorateInput(float Rounding = 5.f) {
  const ImGuiID Id = ImGui::GetItemID();
  if (!Id)
    return;
  const ImVec2 Min = ImGui::GetItemRectMin(), Max = ImGui::GetItemRectMax();
  const bool Active = ImGui::IsItemActive();
  const bool Hovered = ImGui::IsItemHovered();
  const float FocusAmt = Animate(Id ^ 0x3F11u, Active ? 1.f : 0.f, 8.f);
  const float HoverAmt = Animate(Id ^ 0x3F22u, (Active || Hovered) ? 1.f : 0.f, 8.f);
  auto *Draw = ImGui::GetWindowDrawList();
  const ImU32 Border =
      Mix(Mix(Palette::Line, Palette::LineBright, HoverAmt), Palette::Blue, FocusAmt);
  Draw->AddRect(Min, Max, Modulate(Border), Rounding, 0, 1.f);
  if (FocusAmt > .01f)
    Draw->AddLine({Min.x + Rounding, Max.y - 1}, {Max.x - Rounding, Max.y - 1},
                   Modulate(Palette::Blue, FocusAmt), 1.5f);
}

// 扁平客户端按钮，带有内敛的口音和可选的色样。
inline bool Button(const char *Label, ImVec2 Size = {0, 30}, bool Primary = false,
                   ImU32 SwatchColor = 0) {
  const char *End = VisibleTextEnd(Label);
  const ImVec2 TextSize = ImGui::CalcTextSize(Label, End);
  const float ExtraSwatch = SwatchColor ? 22.f : 0.f;
  const ImVec2 ActualSize{
      Size.x > 0 ? Size.x : std::max(72.f, TextSize.x + 26.f + ExtraSwatch),
      Size.y > 0 ? Size.y : 30.f};
  const ImVec2 Min = ImGui::GetCursorScreenPos();
  const ImVec2 Max{Min.x + ActualSize.x, Min.y + ActualSize.y};
  const bool Pressed =
      ImGui::InvisibleButton(Label, ActualSize, ImGuiButtonFlags_EnableNav);
  const ImGuiID Id = ImGui::GetItemID();
  const bool Hovered = ImGui::IsItemHovered();
  const bool Held = ImGui::IsItemActive();
  if (Hovered)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const float HoverAmt = Animate(Id ^ 0x2B19u, Hovered ? 1.f : 0.f, 8.5f);
  const float HeldAmt = Animate(Id ^ 0x2B2Au, Held ? 1.f : 0.f, 12.f);
  auto *Draw = ImGui::GetWindowDrawList();

  if (Primary) {
    const ImU32 TopCol =
        Mix(Mix(Palette::Blue, Palette::LightBlue, HoverAmt * .32f),
            Palette::BlueDeep, HeldAmt * .5f);
    const ImU32 BotCol = Mix(Palette::BlueDeep, Palette::Blue, HoverAmt * .25f);
    Draw->AddRectFilled(Min, Max, Modulate(Mix(TopCol, BotCol, .5f)), 5.f);
    Draw->AddRect(Min, Max,
                  Modulate(Mix(Palette::Blue, Palette::LightBlue, .35f + .45f * HoverAmt)),
                  5.f);
    const ImVec2 Pos{
        Min.x + std::max(6.f, (ActualSize.x - TextSize.x) * .5f),
        Min.y + (ActualSize.y - TextSize.y) * .5f};
    FittedText(Draw, Pos, ActualSize.x - 12.f, IM_COL32(250, 253, 255, 255), Label);
  } else {
    const ImU32 Bg =
        Mix(Mix(Palette::Field, Palette::FieldHover, HoverAmt), Palette::Active, HeldAmt);
    const ImU32 Border =
        Mix(Mix(Palette::Line, Palette::LineBright, HoverAmt), Palette::Blue, HeldAmt * .7f + HoverAmt * .25f);
    Draw->AddRectFilled(Min, Max, Modulate(Bg), 5.f);
    Draw->AddRect(Min, Max, Modulate(Border), 5.f);
    if (SwatchColor) {
      const float SwatchSize = 15.f;
      const float SwatchX = Min.x + 9.f;
      const float SwatchY = Min.y + (ActualSize.y - SwatchSize) * .5f;
      Draw->AddRectFilled({SwatchX, SwatchY},
                          {SwatchX + SwatchSize, SwatchY + SwatchSize},
                          Modulate(SwatchColor), 2.f);
      Draw->AddRect({SwatchX, SwatchY},
                    {SwatchX + SwatchSize, SwatchY + SwatchSize},
                    Modulate(IM_COL32(255, 255, 255, 58)), 2.f);
      const float TextLeft = SwatchX + SwatchSize + 8.f;
      const float Avail = Max.x - TextLeft - 8.f;
      FittedText(Draw,
                 {TextLeft + std::max(0.f, (Avail - TextSize.x) * .5f),
                  Min.y + (ActualSize.y - TextSize.y) * .5f},
                 Avail, Mix(Palette::Muted, Palette::Text, .65f + .35f * HoverAmt),
                 Label);
    } else {
      FittedText(Draw,
                 {Min.x + std::max(6.f, (ActualSize.x - TextSize.x) * .5f),
                  Min.y + (ActualSize.y - TextSize.y) * .5f},
                 ActualSize.x - 12.f,
                 Mix(Palette::Muted, Palette::Text, .72f + .28f * HoverAmt), Label);
    }
  }
  return Pressed;
}

// 紧凑型 16x16 NEVERLOSE 复选框（不会因大型 FramePadding 而拉伸）。
inline bool Checkbox(const char *Label, bool *Value) {
  const char *End = VisibleTextEnd(Label);
  const ImVec2 TextSize = ImGui::CalcTextSize(Label, End);
  constexpr float BoxSize = 16.f;
  const float Height = std::max(24.f, TextSize.y + 6.f);
  const float Width = BoxSize + (TextSize.x > 0 ? 8.f + TextSize.x + 4.f : 0.f);
  const ImVec2 Start = ImGui::GetCursorScreenPos();
  const bool Pressed =
      ImGui::InvisibleButton(Label, {Width, Height}, ImGuiButtonFlags_EnableNav);
  if (Pressed && Value)
    *Value = !*Value;
  const bool Checked = Value && *Value;
  const bool Hovered = ImGui::IsItemHovered();
  if (Hovered)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const ImGuiID Id = ImGui::GetItemID();
  const float CheckAmt = Animate(Id ^ 0x4C11u, Checked ? 1.f : 0.f, 9.f);
  const float HoverAmt = Animate(Id ^ 0x4C22u, Hovered ? 1.f : 0.f, 8.f);

  const float BoxY = Start.y + (Height - BoxSize) * .5f;
  Canvas C{{0, 0}, 1};
  C.FillRect(Start.x, BoxY, BoxSize, BoxSize,
             Mix(Mix(Palette::Field, Palette::FieldHover, HoverAmt),
                 Palette::Blue, CheckAmt),
             2.f);
  C.DrawBorder(Start.x, BoxY, BoxSize, BoxSize,
               Mix(Mix(Palette::Line, Palette::LineBright, HoverAmt),
                   Palette::LightBlue, CheckAmt * .7f),
               2.f);
  if (CheckAmt > .08f) {
    C.DrawIconGlyph(Icon::Check, Start.x + 1.8f, BoxY + 1.8f, 12.4f,
                    WithAlpha(IM_COL32(250, 253, 255, 255), CheckAmt));
  }
  if (TextSize.x > 0) {
    ImGui::GetWindowDrawList()->AddText(
        {Start.x + BoxSize + 8.f, Start.y + (Height - TextSize.y) * .5f},
        Modulate(Mix(Palette::Muted, Palette::Text,
                     Checked ? 1.f : (.55f + .45f * HoverAmt))),
        Label, End);
  }
  return Pressed;
}

// 该参考使用安静的深色胶囊和明亮的圆形拇指。
inline void DrawToggle(const Canvas &C, float X, float CenterY, float Amount,
                       bool Hovered) {
  constexpr float Width = 32.f, Height = 18.f, ThumbRadius = 7.f;
  const float Y = CenterY - Height * .5f;
  C.FillRect(X, Y, Width, Height,
      Mix(Hovered ? Palette::FieldHover : Palette::Field, Palette::Blue, Amount),
      Height * .5f);
  C.DrawBorder(X, Y, Width, Height,
      Mix(Hovered ? Palette::LineBright : Palette::Line, Palette::Blue, Amount),
      Height * .5f);
  C.FillCircle(X + Height * .5f + (Width - Height) * Amount, CenterY, ThumbRadius,
      Mix(IM_COL32(146, 154, 168, 255), IM_COL32(255, 255, 255, 255), Amount));
}

// 胶囊开关排。整行仍然是键盘和指针目标。
inline bool ToggleSwitch(const char *Id, const char *LabelText, bool &Value,
                         float Width, float Height = 30.f) {
  const ImVec2 Start = ImGui::GetCursorScreenPos();
  const bool Hit =
      ImGui::InvisibleButton(Id, {Width, Height}, ImGuiButtonFlags_EnableNav);
  if (Hit)
    Value = !Value;
  const bool Hovered = ImGui::IsItemHovered();
  if (Hovered)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const ImGuiID Key = ImGui::GetItemID();
  const float Amount = Animate(Key ^ 0x4512u, Value ? 1.f : 0.f, 8.f);
  const float HoverAmt = Animate(Key ^ 0x4599u, Hovered ? 1.f : 0.f, 8.f);

  auto *Draw = ImGui::GetWindowDrawList();
  if (LabelText && *LabelText) {
    const float TextY = Start.y + (Height - ImGui::GetFontSize()) * .5f;
    FittedText(Draw, {Start.x, TextY}, std::max(0.f, Width - 44.f),
               Mix(Palette::Text, Palette::LightBlue, HoverAmt * .25f), LabelText);
  }
  DrawToggle(Canvas{{0, 0}, 1, Draw}, Start.x + Width - 34.f,
             Start.y + Height * .5f, Amount, Hovered);
  return Hit;
}

// 细蓝色轨道和白色圆形拇指，没有装饰性发光通道。
inline bool SliderInt(const char *Id, int *Value, int Minimum, int Maximum,
                      float Width, const char *Format = nullptr) {
  const bool HasBadge = Format && Format[0];
  const float BadgeW = HasBadge ? 48.f : 0.f;
  const float TrackW =
      std::max(44.f, Width - (HasBadge ? BadgeW + 8.f : 0.f));
  const ImVec2 Start = ImGui::GetCursorScreenPos();
  ImGui::SetNextItemWidth(TrackW);
  ImGui::PushStyleVar(ImGuiStyleVar_Alpha, 0.f);
  const bool Changed = ImGui::SliderInt(Id, Value, Minimum, Maximum, "",
                                        ImGuiSliderFlags_AlwaysClamp);
  ImGui::PopStyleVar();
  const ImGuiID Key = ImGui::GetItemID();
  const bool Hovered = ImGui::IsItemHovered();
  const bool Active = ImGui::IsItemActive();
  if (Hovered || Active)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const float HoverAmt = Animate(Key ^ 0x6A11u, (Hovered || Active) ? 1.f : 0.f, 9.f);
  const float Height = ImGui::GetItemRectSize().y;
  const float CenterY = Start.y + Height * .5f;
  const float Range = float(std::max(1, Maximum - Minimum));
  const float Fraction =
      std::clamp(float(*Value - Minimum) / Range, 0.f, 1.f);
  const float ThumbX = Start.x + 6.f + (TrackW - 12.f) * Fraction;

  auto *Draw = ImGui::GetWindowDrawList();
  Draw->AddRectFilled({Start.x, CenterY - 2.f}, {Start.x + TrackW, CenterY + 2.f},
                      Modulate(Palette::Field), 2.f);
  Draw->AddRect({Start.x, CenterY - 2.f}, {Start.x + TrackW, CenterY + 2.f},
                Modulate(Palette::Line), 2.f);
  if (ThumbX > Start.x + 1.f) {
    Draw->AddRectFilled({Start.x, CenterY - 2.f}, {ThumbX, CenterY + 2.f},
                        Modulate(Palette::Blue), 2.f);
  }
  Draw->AddCircleFilled({ThumbX, CenterY}, 5.5f + HoverAmt * .4f,
                        Modulate(IM_COL32(255, 255, 255, 255)), 24);

  if (HasBadge) {
    const float BadgeX = Start.x + TrackW + 8.f;
    const float BadgeH = 22.f;
    const float BadgeY = CenterY - BadgeH * .5f;
    Draw->AddRectFilled({BadgeX, BadgeY}, {BadgeX + BadgeW, BadgeY + BadgeH},
                        Modulate(Palette::Field), 3.f);
    Draw->AddRect({BadgeX, BadgeY}, {BadgeX + BadgeW, BadgeY + BadgeH},
                  Modulate(Mix(Palette::Line, Palette::Blue, HoverAmt * .5f)), 3.f);
    char Formatted[32]{};
    std::snprintf(Formatted, sizeof(Formatted), Format, *Value);
    const ImVec2 ValSize = ImGui::CalcTextSize(Formatted);
    Draw->AddText({BadgeX + std::max(3.f, (BadgeW - ValSize.x) * .5f),
                   CenterY - ValSize.y * .5f},
                  Modulate(Palette::Muted), Formatted);
    ImGui::SetCursorScreenPos(Start);
    ImGui::Dummy({TrackW + 8.f + BadgeW, Height});
  }
  return Changed;
}

// 定制 NEVERLOSE 组合框（替换 ImGui 的四方形拆分按钮和带有时尚动画 V 形的白色三角形）。
inline bool BeginCombo(const char *Id, const char *Preview, float Width = 0.f) {
  if (Width > 0.f)
    ImGui::SetNextItemWidth(Width);
  const ImVec2 Min = ImGui::GetCursorScreenPos();
  const float W = Width > 0.f ? Width : ImGui::CalcItemWidth();
  const float H = ImGui::GetFrameHeight();
  const ImVec2 Max{Min.x + W, Min.y + H};
  const ImGuiID Key = ImGui::GetID(Id);
  ImGuiStorage *ParentState = ImGui::GetStateStorage();
#ifdef IMGUI_ENABLE_TEST_ENGINE
  ImGuiTestEngineHook_ItemAdd(ImGui::GetCurrentContext(), Key, ImRect(Min, Max),
                              nullptr);
  ImGuiTestEngineHook_ItemInfo(ImGui::GetCurrentContext(), Key, Id, 0);
#endif
  ImDrawList *FieldDraw = ImGui::GetWindowDrawList();

  ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, 7.f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, {6.f, 6.f});
  ImGui::PushStyleColor(ImGuiCol_PopupBg, Palette::MenuBackground);
  ImGui::PushStyleColor(ImGuiCol_Border, Palette::MenuBorder);
  const bool Open =
      ImGui::BeginCombo(Id, "", ImGuiComboFlags_NoArrowButton | ImGuiComboFlags_PopupAlignLeft);
  if (!Open) {
    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(2);
  }
  const bool Hovered = Open || ImGui::IsItemHovered();
  if (!Open && Hovered)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const float OpenAmt = AnimateIn(ParentState, Key ^ 0x51C1u, Open ? 1.f : 0.f, 9.f);
  const float HoverAmt = AnimateIn(ParentState, Key ^ 0x51C2u, Hovered ? 1.f : 0.f, 8.f);

  FieldDraw->AddRectFilled(
      Min, Max, Modulate(Mix(Palette::Field, Palette::FieldHover, HoverAmt)), 5.f);
  FieldDraw->AddRect(
      Min, Max,
      Modulate(Mix(Mix(Palette::Line, Palette::LineBright, HoverAmt),
                   Palette::Blue, OpenAmt)),
      5.f);
  if (Preview && *Preview) {
    FittedText(FieldDraw, {Min.x + 10.f, Min.y + (H - ImGui::GetFontSize()) * .5f},
               std::max(0.f, W - 32.f), Palette::Text, Preview);
  }
  Canvas{{0, 0}, 1, FieldDraw}.DrawChevron(
      Max.x - 20.f, Min.y + (H - 11.f) * .5f, 11.f,
      Mix(Palette::Muted, Palette::LightBlue, OpenAmt), OpenAmt);
  return Open;
}

inline void EndCombo() {
  ImGui::EndCombo();
  ImGui::PopStyleColor(5);
  ImGui::PopStyleVar(2);
}

inline bool ComboItem(const char *Label, bool Selected) {
  ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
  const bool Clicked = ImGui::Selectable(Label, Selected, 0, {0.f, 26.f});
  ImGui::PopStyleColor(4);

  const ImVec2 Min = ImGui::GetItemRectMin(), Max = ImGui::GetItemRectMax();
  const bool Hovered = ImGui::IsItemHovered();
  if (Hovered)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const float HoverAmt =
      Animate(ImGui::GetItemID() ^ 0x52D3u, (Hovered || Selected) ? 1.f : 0.f, 9.f);
  auto *Draw = ImGui::GetWindowDrawList();
  if (HoverAmt > .01f) {
    Draw->AddRectFilled(
        Min, Max,
        Modulate(Selected ? Palette::Active : Palette::FieldHover, HoverAmt), 2.f);
  }
  if (Selected) {
    Draw->AddRectFilled({Min.x + 2.f, Min.y + 4.f}, {Min.x + 4.5f, Max.y - 4.f},
                        Modulate(Palette::Blue), 1.2f);
    Canvas{{0, 0}, 1, Draw}.DrawIconGlyph(
        Icon::Check, Max.x - 18.f, (Min.y + Max.y) * .5f - 5.5f, 11.f,
        Palette::LightBlue);
  }
  FittedText(Draw,
             {Min.x + 10.f, Min.y + (Max.y - Min.y - ImGui::GetFontSize()) * .5f},
             std::max(0.f, (Max.x - Min.x) - (Selected ? 30.f : 16.f)),
             Selected ? Palette::LightBlue : (Hovered ? Palette::Text : Palette::Muted),
             Label);
  return Clicked;
}

// 自定义 NEVERLOSE 上下文菜单项和子菜单（消除库存白色子菜单三角形）。
inline bool MenuItem(const char *Label, const char *Shortcut = nullptr,
                     bool Selected = false, bool Enabled = true,
                     Icon Glyph = Icon::None, ImTextureID Texture = 0) {
  ImDrawList *Draw = ImGui::GetWindowDrawList();
  ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_TextDisabled, IM_COL32(0, 0, 0, 0));
  // 本机菜单点击矩形包括 ItemSpacing。此处调整间距大小
  // 因此每个渲染器调用者都会获得相同的 32px 行，包括子菜单。
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
      {ImGui::GetStyle().ItemSpacing.x, std::max(4.f, 32.f - ImGui::GetFontSize())});
  const bool Triggered = ImGui::MenuItem(
      Label, (Shortcut && Shortcut[0]) ? Shortcut : nullptr, Selected, Enabled);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(5);

  const ImVec2 Min = ImGui::GetItemRectMin(), Max = ImGui::GetItemRectMax();
  const bool Hovered = Enabled && ImGui::IsItemHovered();
  if (Hovered)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const float HoverAmt =
      Enabled ? Animate(ImGui::GetItemID() ^ 0x8811u, Hovered ? 1.f : 0.f, 10.f) : 0.f;
  if (HoverAmt > .01f) {
    Draw->AddRectFilled({Min.x + 2.f, Min.y + 2.f}, {Max.x - 2.f, Max.y - 2.f},
                        Modulate(Palette::MenuHover, HoverAmt), 2.f);
  }
  const float TextY = Min.y + (Max.y - Min.y - ImGui::GetFontSize()) * .5f;
  const ImU32 LabelCol =
      !Enabled ? Palette::Dim
               : Palette::Text;
  const float ShortcutWidth = Shortcut && Shortcut[0] ? ImGui::CalcTextSize(Shortcut).x : 0.f;
  const bool HasIcon = Glyph != Icon::None || Texture != 0;
  const float TextLeft = HasIcon ? 34.f : 12.f;
  const float IconY = (Min.y + Max.y) * .5f - 7.f;
  if (Texture)
    Draw->AddImage(Texture, {Min.x + 10.f, IconY}, {Min.x + 24.f, IconY + 14.f},
                   {0, 0}, {1, 1}, Modulate(IM_COL32_WHITE, Enabled ? 1.f : .4f));
  else if (HasIcon)
    Canvas{{0, 0}, 1, Draw}.DrawIconGlyph(Glyph, Min.x + 10.f, IconY, 14.f, LabelCol);
  FittedText(Draw, {Min.x + TextLeft, TextY}, Max.x - Min.x - ShortcutWidth - TextLeft - 32.f,
             LabelCol, Label);
  if (Shortcut && Shortcut[0]) {
    const float Sw = ImGui::CalcTextSize(Shortcut).x;
    Draw->AddText({Max.x - Sw - 28.f, TextY},
                  Modulate(Palette::Dim), Shortcut);
  }
  if (Selected) {
    Canvas{{0, 0}, 1, Draw}.DrawIconGlyph(
        Icon::Check, Max.x - 19.f, (Min.y + Max.y) * .5f - 5.5f, 11.f,
        Palette::LightBlue);
  }
  return Triggered;
}

inline bool BeginMenu(const char *Label, bool Enabled = true,
                      Icon Glyph = Icon::None, ImTextureID Texture = 0) {
  ImDrawList *ParentDraw = ImGui::GetWindowDrawList();
  ImGuiStorage *ParentState = ImGui::GetStateStorage();
  const ImGuiID MenuKey = ImGui::GetID(Label);
  ImGui::PushStyleColor(ImGuiCol_Header, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_HeaderHovered, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_HeaderActive, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_TextDisabled, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing,
      {ImGui::GetStyle().ItemSpacing.x, std::max(4.f, 32.f - ImGui::GetFontSize())});
  const bool Opened = ImGui::BeginMenu(Label, Enabled);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(5);

  const ImVec2 Min = ImGui::GetItemRectMin(), Max = ImGui::GetItemRectMax();
  const bool Hovered =
      Enabled && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByPopup);
  if (Hovered)
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  const float Highlight =
      Enabled ? AnimateIn(ParentState, MenuKey ^ 0x8822u,
                          (Hovered || Opened) ? 1.f : 0.f, 10.f)
              : 0.f;
  if (Highlight > .01f) {
    ParentDraw->AddRectFilled({Min.x + 2.f, Min.y + 2.f},
                              {Max.x - 2.f, Max.y - 2.f},
                              Modulate(Palette::MenuHover, Highlight), 2.f);
  }
  const float TextY = Min.y + (Max.y - Min.y - ImGui::GetFontSize()) * .5f;
  const ImU32 LabelColor = Enabled ? Palette::Text : Palette::Dim;
  const bool HasIcon = Glyph != Icon::None || Texture != 0;
  const float TextLeft = HasIcon ? 34.f : 12.f;
  const float IconY = (Min.y + Max.y) * .5f - 7.f;
  if (Texture)
    ParentDraw->AddImage(Texture, {Min.x + 10.f, IconY}, {Min.x + 24.f, IconY + 14.f},
                         {0, 0}, {1, 1}, Modulate(IM_COL32_WHITE, Enabled ? 1.f : .4f));
  else if (HasIcon)
    Canvas{{0, 0}, 1, ParentDraw}.DrawIconGlyph(Glyph, Min.x + 10.f, IconY, 14.f, LabelColor);
  FittedText(ParentDraw, {Min.x + TextLeft, TextY}, Max.x - Min.x - TextLeft - 28.f,
             LabelColor, Label);
  Canvas{{0, 0}, 1, ParentDraw}.DrawChevron(
      Max.x - 18.f, (Min.y + Max.y) * .5f - 5.5f, 11.f,
      !Enabled ? Palette::Dim
               : Mix(Palette::Muted, Palette::LightBlue, Highlight),
      -.5f);
  return Opened;
}

inline void MenuSeparator() {
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {0, 0});
  ImGui::Dummy({1.f, 4.f});
  const ImVec2 Pos = ImGui::GetCursorScreenPos();
  ImGui::GetWindowDrawList()->AddLine(
      {Pos.x + 6.f, Pos.y}, {Pos.x + ImGui::GetContentRegionAvail().x - 6.f, Pos.y},
      Modulate(Palette::Line));
  ImGui::Dummy({1.f, 5.f});
  ImGui::PopStyleVar();
}

inline void DrawAvatar(const Canvas &Painter, float X, float Y) {
  const float Radius = 14;
  for (int Index = -14; Index < 14; ++Index) {
    const float HalfWidth =
        std::sqrt(Radius * Radius - (Index + .5f) * (Index + .5f));
    const int GradientStep = Index + 14;
    Painter.FillRect(X - HalfWidth, Y + Index, HalfWidth * 2, 1.1f,
                     IM_COL32(20 + GradientStep * 3, 68 + GradientStep * 4,
                              148 + GradientStep * 3, 255));
  }
  Painter.FillCircle(X + 4.5f, Y - 5, 2.8f, IM_COL32(227, 242, 255, 255));
  for (int Index = -13; Index < 14; ++Index) {
    const float OffsetX = static_cast<float>(Index);
    const float Bottom = std::sqrt(Radius * Radius - OffsetX * OffsetX);
    const float Ridge =
        std::clamp(-5.f + std::abs(OffsetX + 3) * 1.05f, -Bottom, Bottom);
    Painter.FillRect(X + OffsetX, Y + Ridge, 1.1f, Bottom - Ridge,
                     IM_COL32(34, 86, 152, 255));
    const float Snow =
        (std::min)(Bottom,
                   Ridge + (std::max)(0.f, 4.f - std::abs(OffsetX + 3) * .65f));
    Painter.FillRect(X + OffsetX, Y + Ridge, 1.1f, Snow - Ridge,
                     IM_COL32(214, 236, 255, 255));
    const float ForegroundHeight =
        std::clamp(2.f + std::abs(OffsetX - 5) * .45f, -Bottom, Bottom);
    Painter.FillRect(X + OffsetX, Y + ForegroundHeight, 1.1f,
                     Bottom - ForegroundHeight, IM_COL32(16, 42, 78, 255));
  }
  Painter.DrawList->AddCircle(Painter.ToScreen(X, Y), Radius * Painter.Scale,
                              Modulate(Palette::Blue, .65f), 36, 1.2f * Painter.Scale);
}

} // 命名空间 AegisNT::NlDrawing
