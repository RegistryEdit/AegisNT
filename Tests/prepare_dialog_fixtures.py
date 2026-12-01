"""提取实际对话框布局；绝不包含操作系统操作回调。"""
from pathlib import Path
import re

Root = Path(__file__).resolve().parents[1]
Output = Root / "Bin" / "OperationTests" / "OriginalDialogLayouts.h"


def Read(Name):
    return (Root / Name).read_text(encoding="utf-8-sig")


def LayoutPrefix(Name, Function):
    Source = Read("Source/UI/Pages/" + Name)
    Start = Source.index("auto *Dialog =", Source.index(Function))
    End = Source.index("QObject::connect(", Start)
    return Source[Start:End]


Main = Read("AegisNT.cpp")
LabelStart = Main.index("FluentLabelBase *MakeLabel(")
LabelEnd = Main.index("IconWidget *MakeGlyph(", LabelStart)
Labels = Main[LabelStart:LabelEnd].replace(
    "const QColor &Color, QFont::Weight Weight)",
    "const QColor &Color, QFont::Weight Weight = QFont::Normal)")

Code = r'''// Generated from production source by Tests/prepare_dialog_fixtures.py.
#pragma once
#include <QDialog>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QFluent/Label.h>
#include <QFluent/CheckBox.h>
#include <QFluent/PushButton.h>
#include <QFluent/TextEdit.h>
namespace DialogFixtures {
QColor PrimaryTextColor() { return KTextPrimary; }
QColor MutedTextColor() { return KTextMuted; }
QColor ConfiguredColor(const char *, const QColor &Fallback) { return Fallback; }
struct FixturePalette { QColor Accent = KAccent; };
FixturePalette CurrentThemePalette() { return {}; }
PushButton *MakeButton(const QString &Text, bool Primary = false) {
    return Primary ? new PrimaryPushButton(Text) : new PushButton(Text);
}
void ConfigureToolbarLayout(QHBoxLayout *Layout) { Layout->setContentsMargins(0, 0, 0, 0); }
'''
Colors = "\n".join(re.findall(r'^const QColor K(?:TextPrimary|TextMuted|Accent)\([^\n]+', Main, re.MULTILINE))
Code = Code.replace("QColor PrimaryTextColor()", Colors + "\nQColor PrimaryTextColor()")
Code += Labels
Code += 'class Layouts : public QWidget {\npublic:\n'
Code += 'MessageBoxBase *Terminate() {\n'
Code += '''const QString TitleText = "Terminate";
const QString DescriptionText = "Select how to terminate 1 selected process(es). This may cause data loss.";
const QStringList Choices{"R0ZwTerminateProcess", "R0TerminateProcessThreads", "R0WriteZeroMemoryToProcess", "R3PatchThreadRun", "R3NtTerminate", "R3KillProcessForce", "R3RunInjectProc"};
QWidget *ParentWindow = nullptr;
'''
Code += LayoutPrefix("TaskManagerPage.cpp", "void ShowChoiceDialog(")
Code += 'QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog, &QDialog::reject);\nreturn Dialog;\n}\n'
Code += 'QDialog *LoadDriver() {\n'
Code += LayoutPrefix("DriverPage.cpp", "void ShowLoadDriverDialog()")
Code += 'QObject::connect(CancelButton, &QPushButton::clicked, Dialog, &QDialog::reject);\nreturn Dialog;\n}\n'
Code += 'QDialog *Firewall() {\nQWidget *Parent = this; int PrefillPort = 0; const QString PrefillBaseProtocol; bool PrefillV6 = false;\n'
Code += LayoutPrefix("NetworkPage.cpp", "void ShowAddFirewallRuleDialog(")
Code += 'QObject::connect(CancelButton, &QPushButton::clicked, Dialog, &QDialog::reject);\nreturn Dialog;\n}\n};\n}\n'
Output.parent.mkdir(parents=True, exist_ok=True)
Output.write_text(Code, encoding="utf-8")
print("Extracted Terminate, Load Driver and Firewall layouts from production source")
