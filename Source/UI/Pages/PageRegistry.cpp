// ============================================================
// 页面注册表定义（英文标题/副标题，运行时按
// ActiveLanguage 经TranslateObject 翻译为中文）。
// ============================================================
#include "PageRegistry.h"

namespace AegisNT {

const std::array<PageDefinition, KDesktopPageCount> &PageDefinitions() {
  static constexpr std::array<PageDefinition, KDesktopPageCount> Pages{{
      {"Information",
       "Application overview, environment status, and system information.",
       Fluent::IconType::INFO},
      {"Task", "Monitor system tasks in real-time.", Fluent::IconType::PEOPLE},
      {"Monitor", "System and process activity monitoring.",
       Fluent::IconType::VIEW},
      {"Registry", "Registry protection and management.",
       Fluent::IconType::CODE},
      {"File", "File protection and management.", Fluent::IconType::DOCUMENT},
      {"Window", "Window enumeration and management.",
       Fluent::IconType::BACK_TO_WINDOW},
      {"Driver", "Kernel driver enumeration and service control.",
       Fluent::IconType::DEVELOPER_TOOLS},
      {"Memory", "Read and write process memory through the kernel driver.",
       Fluent::IconType::TILES},
      {"Table", "Inspect kernel system table addresses and timing data.",
       Fluent::IconType::LAYOUT},
      {"Callback", "View and manage callback function registrations.",
       Fluent::IconType::SYNC},
      {"Payload", "Payload generation and reverse shell tools.",
       Fluent::IconType::SEND},
      {"ModuleRun", "Configure and execute runtime modules.",
       Fluent::IconType::PLAY},
      {"ModuleManager", "Manage installed modules and dependencies.",
       Fluent::IconType::LIBRARY},
      {"Console", "Integrated command-line console for debugging.",
       Fluent::IconType::COMMAND_PROMPT},
      {"Chat", "Real-time chat client with online user list and private messaging.",
       Fluent::IconType::CHAT},
      {"Settings", "Application settings and configuration options.",
       Fluent::IconType::SETTING},
      {"KernelInspector",
       "Inspect kernel memory, objects, filters, networking, and security "
       "state.",
       Fluent::IconType::SEARCH},
      {"ServiceManager", "Windows services and kernel driver management.",
       Fluent::IconType::DEVELOPER_TOOLS},
      {"Network",
       "TCP/UDP connection table and kernel WFP firewall rule management.",
       Fluent::IconType::GLOBE},
      {"Snapshot",
       "Capture, persist, and compare process, driver, and callback snapshots.",
       Fluent::IconType::SEARCH},
      {"Disk", "AegisDisk protection, blocked events, and one-shot allow tokens.",
       Fluent::IconType::SAVE},
      {"KernelResearch",
        "Symbols, integrity baselines, big pool, objects, and address ownership.",
        Fluent::IconType::SEARCH},
      {"Hook", "Install, inspect, verify, and restore kernel hooks.",
       Fluent::IconType::DEVELOPER_TOOLS},
      {"Account", "User account management and license server authentication.",
       Fluent::IconType::PEOPLE},
      {"HotKeys", "Enumerate system-wide registered global hotkeys.",
       Fluent::IconType::EXPRESSIVE_INPUT_ENTRY},
      {"Kernel diagnostics", "Thread stacks, VAD trees, I/O latency, and IPC relationships.", Fluent::IconType::SEARCH},
      {"Visual", "Desktop overlays and visual effects.", Fluent::IconType::PALETTE},
      {"Debugger", "Memory scanning, address tables, process debugging, pointers and scripts.",
       Fluent::IconType::DEVELOPER_TOOLS},
  }};
  return Pages;
}

std::span<const PageDefinition> ConsolePageDefinitions() {
  return std::span(PageDefinitions()).first<KConsolePageCount>();
}

} // 命名空间 AegisNT
