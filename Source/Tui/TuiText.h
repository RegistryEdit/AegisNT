#pragma once

#include "TuiColor.h"
#include <QChar>
#include <QList>
#include <QString>
#include <algorithm>
#include <string>
#include <vector>

namespace AegisNT::Tui {

// Win32 宿主可能对宽度不确定的字形和组合字形采用不同宽度。
// 读取器启动前安装一次；纯布局测试使用下方的 wcwidth。
inline int (*TerminalNativeCellWidth)(char32_t) = nullptr;

// 使用终端显示单元，而非 UTF-8 字节或 UTF-16 代码单元。组合标记不增加
// 宽度；中日韩/全角字符及常见表情符号占两个单元。
inline int TerminalCellWidth(char32_t C) {
  if (C >= 0xa0 && TerminalNativeCellWidth) {
    const int Measured = TerminalNativeCellWidth(C);
    if (Measured >= 0) return Measured;
  }
  const auto Category = QChar::category(C);
  if (C < 32 || (C >= 0x7f && C < 0xa0) || Category == QChar::Mark_NonSpacing ||
      Category == QChar::Mark_Enclosing || Category == QChar::Other_Format)
    return 0;
  return C >= 0x1100 && (C <= 0x115f || C == 0x2329 || C == 0x232a ||
                         (C >= 0x2e80 && C <= 0xa4cf && C != 0x303f) ||
                         (C >= 0xac00 && C <= 0xd7a3) ||
                         (C >= 0xf900 && C <= 0xfaff) ||
                         (C >= 0xfe10 && C <= 0xfe19) ||
                         (C >= 0xfe30 && C <= 0xfe6f) ||
                         (C >= 0xff00 && C <= 0xff60) ||
                         (C >= 0xffe0 && C <= 0xffe6) ||
                         (C >= 0x1f300 && C <= 0x1faff) ||
                         (C >= 0x20000 && C <= 0x3fffd))
             ? 2
             : 1;
}

inline std::u32string TerminalCodepoints(const std::string &Text) {
  const auto Points =
      QString::fromUtf8(Text.data(), static_cast<qsizetype>(Text.size()))
          .toUcs4();
  return {Points.begin(), Points.end()};
}

inline std::string TerminalUtf8(const std::u32string &Text) {
  return QString::fromUcs4(Text.data(), static_cast<qsizetype>(Text.size()))
      .toUtf8()
      .toStdString();
}

inline int TerminalWidth(const std::u32string &Text) {
  int Width = 0;
  for (char32_t C : Text)
    Width += TerminalCellWidth(C);
  return Width;
}

inline int TerminalWidth(const std::string &Text) {
  return TerminalWidth(TerminalCodepoints(StripTerminalStyles(Text)));
}

inline std::string TerminalFit(const std::string &Text, int Width,
                               bool Right = false) {
  if (Width <= 0)
    return {};
  auto Points = TerminalCodepoints(Text);
  for (char32_t &C : Points)
    if (C < 32 || (C >= 0x7f && C < 0xa0))
      C = U' '; // 绝不允许表格数据注入终端控制序列。
  const bool Truncate = TerminalWidth(Points) > Width;
  const std::u32string Ellipsis = TerminalCellWidth(U'\u2026') <= Width ? U"\u2026" : U".";
  const int Budget = Width - (Truncate ? TerminalWidth(Ellipsis) : 0);
  std::u32string Out;
  int Used = 0;
  for (char32_t C : Points) {
    const int Cells = TerminalCellWidth(C);
    if (Used + Cells > Budget)
      break;
    Out += C;
    Used += Cells;
  }
  if (Truncate) {
    Out += Ellipsis;
    Used += TerminalWidth(Ellipsis);
  }
  const std::string Padding(static_cast<size_t>(Width - Used), ' ');
  return Right ? Padding + TerminalUtf8(Out) : TerminalUtf8(Out) + Padding;
}

// 纯行编辑状态，由 Win32 读取器和回归测试共用。
// 仅 shell 传入命令历史；密码/表单字段绝不传入。
inline bool TerminalContinuation(char32_t C) {
  const auto Category = QChar::category(C);
  return Category == QChar::Mark_NonSpacing || Category == QChar::Mark_Enclosing || Category == QChar::Other_Format;
}
struct TerminalEditor {
  std::u32string Text;
  size_t Cursor = 0;
  static constexpr size_t MaxLength = 8192;

  void Set(const std::string &Value) {
    Text = TerminalCodepoints(Value);
    if (Text.size() > MaxLength)
      Text.resize(MaxLength);
    Cursor = Text.size();
  }
  void Insert(char32_t C) {
    if (C >= 32 && C != 0x7f && Text.size() < MaxLength) {
      Text.insert(Text.begin() + static_cast<ptrdiff_t>(Cursor), C);
      ++Cursor;
    }
  }
  void Left() {
    if (!Cursor)
      return;
    --Cursor;
    while (Cursor && TerminalContinuation(Text[Cursor]))
      --Cursor;
  }
  void Right() {
    if (Cursor >= Text.size())
      return;
    ++Cursor;
    while (Cursor < Text.size() && TerminalContinuation(Text[Cursor]))
      ++Cursor;
  }
  void Backspace() {
    const size_t End = Cursor;
    Left();
    Text.erase(Cursor, End - Cursor);
  }
  void Delete() {
    const size_t Begin = Cursor;
    Right();
    Text.erase(Begin, Cursor - Begin);
    Cursor = Begin;
  }
  // Ctrl+W / Ctrl+Backspace：删除前一个词并返回剪切内容，
  // 供 Ctrl+Y 恢复。
  std::u32string EraseWord() {
    const size_t End = Cursor;
    while (Cursor && Text[Cursor - 1] == U' ')
      --Cursor;
    while (Cursor && Text[Cursor - 1] != U' ')
      --Cursor;
    const std::u32string Killed = Text.substr(Cursor, End - Cursor);
    Text.erase(Cursor, End - Cursor);
    return Killed;
  }
  // Ctrl+Left：跳到当前词或前一个词的开头。
  void WordLeft() {
    while (Cursor && Text[Cursor - 1] == U' ')
      --Cursor;
    while (Cursor && Text[Cursor - 1] != U' ')
      --Cursor;
  }
  // Ctrl+Right：跳到下一个词的开头。
  void WordRight() {
    while (Cursor < Text.size() && Text[Cursor] != U' ')
      ++Cursor;
    while (Cursor < Text.size() && Text[Cursor] == U' ')
      ++Cursor;
  }
  // Ctrl+Delete：删除光标前方的词（包括其后的
  // 分隔符），并返回剪切内容以供恢复。
  std::u32string DeleteWord() {
    const size_t Begin = Cursor;
    while (Cursor < Text.size() && Text[Cursor] != U' ')
      ++Cursor;
    while (Cursor < Text.size() && Text[Cursor] == U' ')
      ++Cursor;
    const std::u32string Killed = Text.substr(Begin, Cursor - Begin);
    Text.erase(Begin, Cursor - Begin);
    Cursor = Begin;
    return Killed;
  }
  // Ctrl+V / 恢复剪切内容：插入 ZZKEEP0006250000ZZ 片段，并遵守 ZZKEEP0006250001ZZ 限制。
  void InsertText(const std::string &Value) {
    for (const char32_t C : TerminalCodepoints(Value))
      Insert(C);
  }
};

// 计算候选项的最长公共前缀（忽略 ASCII 大小写），供 Tab 使用，
// 使 "use fi" 在列出候选项前先扩展为 "use File"。
inline std::string TerminalCommonPrefix(const std::vector<std::string> &Texts) {
  if (Texts.empty())
    return {};
  std::u32string Common = TerminalCodepoints(Texts.front());
  const auto Lower = [](char32_t C) {
    return C >= U'A' && C <= U'Z' ? C + (U'a' - U'A') : C;
  };
  for (size_t I = 1; I < Texts.size() && !Common.empty(); ++I) {
    const auto Points = TerminalCodepoints(Texts[I]);
    size_t J = 0;
    while (J < Common.size() && J < Points.size() &&
           Lower(Common[J]) == Lower(Points[J]))
      ++J;
    Common.resize(J);
  }
  return TerminalUtf8(Common);
}

} // 命名空间 AegisNT::Tui
