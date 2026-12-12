#pragma once

#include "../../../AppContext.h"
#include <QFluent/LineEdit.h>
#include <QKeyEvent>
#include <QSet>
#include <QShortcut>
#include <algorithm>
#include <utility>

namespace AegisNT {

class SettingsSearch final : public SearchLineEdit {
public:
  explicit SettingsSearch(QWidget *EmptyState)
      : EmptyState(EmptyState) {
    setObjectName("SettingsSearch");
    setPlaceholderText("Search settings");
    setAccessibleName(placeholderText());
    EmptyState->hide();
    connect(this, &QLineEdit::textChanged, this, &SettingsSearch::Refresh);
    connect(new QShortcut(QKeySequence::Find, this), &QShortcut::activated,
            this, [this] {
              setFocus(Qt::ShortcutFocusReason);
              selectAll();
            });
  }

  void AddSection(QWidget *Heading, const QString &Title) {
    Sections.append({Heading, Keywords(Title), {}});
  }

  void AddRow(QWidget *Row, const QString &Title = {}, const QString &Description = {}) {
    auto &Group = Sections.last();
    Group.Rows.append({Row, Group.Keywords + ' ' + Keywords(Title) + ' ' + Keywords(Description)});
  }

  void SetAvailable(QWidget *Widget, bool Available) {
    if (Available)
      Unavailable.remove(Widget);
    else
      Unavailable.insert(Widget);
  }

  void Refresh() {
    const auto Terms = text().simplified().toCaseFolded().split(' ', Qt::SkipEmptyParts);
    bool AnyMatch = false;
    for (const auto &Group : std::as_const(Sections)) {
      const bool GroupAvailable = !Unavailable.contains(Group.Heading);
      bool GroupMatches = false;
      for (const auto &Item : Group.Rows) {
        const bool Show = GroupAvailable && !Unavailable.contains(Item.Widget) &&
            std::all_of(Terms.cbegin(), Terms.cend(), [&](const QString &Term) {
              return Item.Keywords.contains(Term);
            });
        if (Item.Widget->isHidden() == Show)
          Item.Widget->setVisible(Show);
        GroupMatches |= Show;
      }
      Group.Heading->setVisible(GroupMatches);
      AnyMatch |= GroupMatches;
    }
    EmptyState->setVisible(!AnyMatch);
  }

protected:
  void keyPressEvent(QKeyEvent *Event) override {
    if (Event->key() == Qt::Key_Escape && !text().isEmpty()) {
      clear();
      Event->accept();
      return;
    }
    SearchLineEdit::keyPressEvent(Event);
  }

private:
  static QString Keywords(const QString &Source) {
    QString Result = Source;
    const auto &Languages = ApplicationContext().LanguageResources;
    for (const auto &Catalog : Languages) {
      const auto Translation = Catalog.value(Source).toString();
      if (!Translation.isEmpty() && Translation != Source)
        Result += ' ' + Translation;
    }
    return Result.toCaseFolded();
  }

  struct Entry {
    QWidget *Widget;
    QString Keywords;
  };
  struct Section {
    QWidget *Heading;
    QString Keywords;
    QList<Entry> Rows;
  };
  QList<Section> Sections;
  QSet<QWidget *> Unavailable;
  QWidget *EmptyState;
};

}
