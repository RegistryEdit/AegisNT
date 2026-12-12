// ============================================================
// 页面注册表：侧边栏页面的标题/副标题/图标定义，
// 主窗口据此生成导航项与懒加载容器。
// ============================================================
#pragma once

#include <QFluent/FluentIcon.h>

#include <array>
#include <span>

namespace AegisNT {

struct PageDefinition {
  const char *Title;
  const char *Subtitle;
  Fluent::IconType Icon;
};

// 保持已有路由编号；桌面专属页面追加在共享页面之后。
inline constexpr int KVisualPageIndex = 26;
inline constexpr int KDebugerPageIndex = 27;
inline constexpr int KDesktopPageCount = 28;
inline constexpr int KConsolePageCount = 26;
const std::array<PageDefinition, KDesktopPageCount> &PageDefinitions();
std::span<const PageDefinition> ConsolePageDefinitions();

} // 命名空间 AegisNT
