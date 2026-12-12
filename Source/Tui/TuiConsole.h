#pragma once
// ============================================================
// 控制台窗口生命周期与行式 I/O（两种模式共用）。
// ------------------------------------------------------------
// GUI 日志由管道捕获；交互式提示符由独立子进程持有控制台，
// 避免关闭终端窗口杀掉主 GUI。
// --console 模式：默认独占控制台输入；--reuse-console 显式复用等待中的宿主。
// 本文件不包含任何全屏 TUI 头：控制台前端是纯行式提示符。
// ============================================================

#include "TuiPlatform.h"
#include "TuiColor.h"
#include <windows.h>

#include <functional>
#include <vector>

namespace AegisNT::Tui {

// 旧版嵌入辅助函数；GUI 启动路径已不再需要控制台。
bool AttachConsoleForGui();

// 默认不 ZZKEEP0007180000ZZ 到父 shell，ZZKEEP0007180001ZZ 子系统程序的父 shell 不一定等待，
// 会争抢 ZZKEEP0007190000ZZ。ZZKEEP0007190001ZZ 仅供显式 --reuse-console + 宿主等待使用。
bool AttachConsoleForConsoleOnly(bool ReuseParent = false);

// ZZKEEP0007200000ZZ 控制台收到 ZZKEEP0007200001ZZ 并已 ZZKEEP0007200002ZZ 后，释放旧控制台句柄；
// 下次设置开关重新启用时，AttachConsoleForGui 会创建新的控制台窗口。
void ReleaseDetachedGuiConsole();

// 是否为 GUI 模式建立了私有控制台。
bool TuiConsoleAttached();

// 显示/隐藏控制台窗口。隐藏只做窗口操作，stdout 重定向保持有效，
// 因此隐藏期间日志仍进入转录缓冲，显示时回放。
void ShowConsoleWindow(bool Show);
bool IsConsoleVisible();

// 控制台窗口句柄是否仍然有效（用户强行关闭后可能已销毁）。
bool ConsoleWindowAlive();

// 写入控制台（ZZKEEP0007210000ZZ 字节，内部转 ZZKEEP0007210001ZZ 走 ZZKEEP0007210002ZZ，不碰 ZZKEEP0007210003ZZ ZZKEEP0007210004ZZ）。
// 支持传统控制台及 ConPTY；不以 HWND 是否可见判断输出能力。
void WriteConsoleText(const char *Data, size_t Size);

// 写入一行并按需换行（便捷重载）。
void WriteConsoleLine(const std::string &Text);
void WriteConsoleFeedback(const std::string &Text); // 界面进度，绝非管道的搜索数据。

// 我们持有的 CONOUT$ 写句柄（无效值表示未绑定）。
HANDLE ConsoleWriteHandle();

// 为进程内 ZZKEEP0007220000ZZ 管道在主线程捕获显示输出。
// RAII 保证每条提前返回路径都恢复写入器；绝不用于输入表单。
class ConsoleOutputCapture {
public:
  ConsoleOutputCapture();
  ~ConsoleOutputCapture();
  ConsoleOutputCapture(const ConsoleOutputCapture &) = delete;
  ConsoleOutputCapture &operator=(const ConsoleOutputCapture &) = delete;
  std::string Text;
  bool Failed = false;
  static void MarkFailed();
private:
  ConsoleOutputCapture *Previous;
};

// 把 ZZKEEP0007230000ZZ(ZZKEEP0007230001ZZ) 临时指向控制台，停止前端时由
// RestoreStdoutBinding() 还原到捕获管道。
void BindStdoutToConsole();
void RestoreStdoutBinding();

// 还原控制台模式与标题（退出时调用一次）。
void RestoreConsole();

// ------------------------------------------------------------
// ANSI 上色
// ------------------------------------------------------------

enum class AnsiColor {
  Default,
  Red,
  Green,
  Yellow,
  Blue,
  Magenta,
  Cyan,
  White,
  Gray
};

// 附加控制台句柄后选择运行时颜色能力。
// None 使记录文本和 ZZKEEP0007240000ZZ 输出保持纯文本；经典 conhost
// 在 VT 序列不可用时也使用 Ansi16；ZZKEEP0007250000ZZ Terminal/ZZKEEP0007250001ZZ
// 以及其他声明支持 24 位颜色的宿主使用 TrueColor。
TerminalColorMode GetTerminalColorMode();
bool TerminalTrueColorEnabled();

// ANSI 是否可用：ZZKEEP0007260000ZZ 非空，或本进程输出句柄没有启用
// ZZKEEP0007270000ZZ 时返回 false。
bool AnsiEnabled();
bool ConsoleVtEnabled(); // 独立于 NO_COLOR 的功能支持情况。

// 关闭颜色时原样返回 Text；否则包一层 SGR 序列。
std::string AnsiColorize(const std::string &Text, AnsiColor Color,
                         bool Bold = false);
std::string RgbColorize(const std::string &Text, RgbColor Color,
                        bool Bold = false, bool Underline = false);

// ------------------------------------------------------------
// 行读取
// ------------------------------------------------------------

// 读到换行为止（不走 ZZKEEP0007280000ZZ ZZKEEP0007280001ZZ，以便关闭回显）。Prompt 非空时先输出。
// Echo=false 时显示星号（密码），不记录历史。支持光标、补全与整字删除。
// 返回 false 表示 EOF / 终端关闭 / Esc / Ctrl+C / 读取中断。
struct ConsoleLineOptions {
  std::function<std::string()> PromptFactory;
  std::vector<std::string> *History = nullptr;
  std::vector<std::string> Completions;
  // 提示符输入为空时，ZZKEEP0007300000ZZ/ZZKEEP0007300001ZZ 提交 prev-page/next-page（仅限 shell；
  // 读取表单/密码时这些按键无效）。
  bool ControlPaging = false;
};

bool ReadConsoleLine(const char *Prompt, bool Echo, std::string &Line,
                     const ConsoleLineOptions &Options = {});
bool ConsoleInputEnded();
void InterruptConsoleRead();
void ResetConsoleReadInterrupt();
// 仅清空可见视口；保留滚动历史以供选择和复制。
void ClearConsoleScreen();
// 清空整个缓冲区，包括滚动历史（显式执行 `cls`）。
void ClearConsoleBuffer();

} // 命名空间 AegisNT::Tui
