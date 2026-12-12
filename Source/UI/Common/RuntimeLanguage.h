#pragma once

#include <QObject>
#include <QString>
#include <functional>

class ComboBox;
class QComboBox;
class QTableWidget;
class QWidget;
class QModelIndex;

namespace AegisNT {
QString TranslateText(const QString &Text);
// 在文本到达标签/按钮前设置显示文本；保留原文以便切换语言，
// 并在值相同时避免重复翻译与布局。
void SetLocalizedText(QObject *Object, const QString &Source);
QString CanonicalComboText(const ComboBox *Combo);
QString CanonicalComboText(const QComboBox *Combo);
QString DisplayTableText(const QModelIndex &Index);
void InstallTableTranslation(QTableWidget *Table);
void TranslateObjectTree(QObject *Root);
void ScheduleLanguageRefresh(QObject *Object);
void ApplyApplicationLanguage(const QString &Language);
void ApplyWorkspaceLanguage(const QString &Language);
void RevealWorkspacePage(QWidget *Page, const std::function<void()> &Reveal);

class RuntimeLanguageFilter final : public QObject {
public:
    using QObject::QObject;
protected:
    bool eventFilter(QObject *Watched, QEvent *Event) override;
};
}
