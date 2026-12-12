#pragma once

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QDynamicPropertyChangeEvent>
#include <QHeaderView>
#include <QHash>
#include <QKeySequenceEdit>
#include <QLineEdit>
#include <QMenu>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QStringList>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVariantMap>
#include <memory>
#include <utility>

#pragma push_macro("DELETE")
#pragma push_macro("ERROR")
#pragma push_macro("TRANSPARENT")
#undef DELETE
#undef ERROR
#undef TRANSPARENT
#include <QFluent/StyleSheet.h>
#include <QFluent/Theme.h>
#pragma pop_macro("DELETE")
#pragma pop_macro("ERROR")
#pragma pop_macro("TRANSPARENT")

namespace AegisNT::FluentMaterial {

inline void ApplyWindowStyle(QWidget *Window, const QString &Style, int Material) {
  if (Window->styleSheet() != Style)
    Window->setStyleSheet(Style);
  Window->setProperty("ThemeStyledMaterial", Material);
}

inline bool IsGlass(const QWidget *Widget) {
  for (auto *Parent = Widget; Parent; Parent = Parent->parentWidget()) {
    const auto Material = Parent->property("ThemeBackdropEffectiveMaterial");
    if (Material.isValid())
      return Material.toInt() == 3;
  }
  return false;
}

inline QString ColorText(const QColor &Color) {
  return QStringLiteral("rgba(%1, %2, %3, %4)")
      .arg(Color.red()).arg(Color.green()).arg(Color.blue()).arg(Color.alpha());
}

inline QColor ControlColor(const char *Name, const QColor &Fallback) {
  const auto Colors = qApp->property("AegisGlassControlPalette").toMap();
  const auto Color = Colors.value(QString::fromLatin1(Name)).value<QColor>();
  return Color.isValid() ? Color : Fallback;
}

inline const char *ControlRole(QWidget *Widget) {
  if (Widget->property("AegisGlassViewport").toBool())
    return "viewport";
  if (qobject_cast<QMenu *>(Widget))
    return Widget->inherits("RoundMenu") ? "menuHost" : "menu";
  if (qobject_cast<QHeaderView *>(Widget))
    return "header";
  if (Widget->inherits("MenuActionListWidget"))
    return "menuView";
  if (qobject_cast<QAbstractItemView *>(Widget))
    return "view";
  if (qobject_cast<QLineEdit *>(Widget)) {
    if (qobject_cast<QAbstractSpinBox *>(Widget->parentWidget()) ||
        qobject_cast<QKeySequenceEdit *>(Widget->parentWidget()))
      return "embeddedInput";
    return "input";
  }
  if (qobject_cast<QTextEdit *>(Widget) || qobject_cast<QPlainTextEdit *>(Widget) ||
      qobject_cast<QAbstractSpinBox *>(Widget) || qobject_cast<QKeySequenceEdit *>(Widget) ||
      qobject_cast<QComboBox *>(Widget) || Widget->inherits("ComboBox"))
    return "input";
  if (qobject_cast<QAbstractScrollArea *>(Widget))
    return "scroll";
  if (Widget->property("LiquidGlassSurface").toBool())
    return "surface";
  if (!qobject_cast<QPushButton *>(Widget) && !qobject_cast<QToolButton *>(Widget))
    return nullptr;
  // These controls already carry semantic or deliberately transparent fills.
  // Leave their own sources, icon padding and checked/primary states intact.
  const QByteArray Class = Widget->metaObject()->className();
  if (Class.contains("Primary") || Class.contains("Transparent") ||
      Class.contains("Toggle") || Class.contains("Hyperlink") ||
      Widget->objectName().startsWith("TitleBar") ||
      Widget->objectName() == "lineEditButton" ||
      qobject_cast<QAbstractSpinBox *>(Widget->parentWidget()))
    return nullptr;
  return "button";
}

// Appended to the widget's existing QFluent composition. Returning an empty
// suffix restores its original source when the material changes away from glass.
class MaterialStyleSheet final : public StyleSheetBase {
public:
  explicit MaterialStyleSheet(QWidget *Widget) : Target(Widget) {}

  QString content(Fluent::ThemeMode = Fluent::ThemeMode::AUTO) const override {
    if (!Target || !IsGlass(Target))
      return {};
    const bool Dark = Theme::isDark();
    const QString Role = Target->property("AegisGlassControlRole").toString();
    const auto Palette = qApp->property("AegisGlassControlPalette").toMap();
    const QColor Accent = Theme::themeColor();
    struct StyleCache {
      bool Dark = false;
      QColor Accent;
      QVariantMap Palette;
      QHash<QString, QString> Styles;
    };
    static thread_local StyleCache Cache;
    if (Cache.Dark != Dark || Cache.Accent != Accent || Cache.Palette != Palette)
      Cache = {Dark, Accent, Palette, {}};
    const auto Existing = Cache.Styles.constFind(Role);
    if (Existing != Cache.Styles.cend())
      return Existing.value();
    const QString Style = BuildStyle(Role, Dark);
    Cache.Styles.insert(Role, Style);
    return Style;
  }

  static QString BuildStyle(const QString &Role, bool Dark) {
    const auto C = [Dark](const char *Name, const QColor &Light, const QColor &DarkColor) {
      return ColorText(ControlColor(Name, Dark ? DarkColor : Light));
    };
    const QString Text = C("text", QColor("#1a1a1a"), QColor("#f3f5f8"));
    const QString Muted = C("muted", QColor("#626975"), QColor("#aeb8c6"));
    const QString Border = C("border", QColor(255, 255, 255, 88), QColor(218, 231, 250, 38));
    const QString TopRim = C("topRim", QColor(255, 255, 255, 172), QColor(235, 244, 255, 92));
    const QString Accent = ColorText(ControlColor("accent", Theme::themeColor()));
    const QString Input = C("input", QColor(255, 255, 255, 72), QColor(30, 36, 47, 40));
    const QString Hover = C("hover", QColor(255, 255, 255, 104), QColor(60, 73, 94, 72));
    const QString Focus = C("focus", QColor(255, 255, 255, 132), QColor(32, 42, 57, 106));
    const QString Table = C("table", QColor(255, 255, 255, 72), QColor(26, 32, 44, 32));
    const QString Header = C("header", QColor(239, 245, 255, 112), QColor(36, 48, 66, 100));
    const QString Selected = C("selection", QColor(70, 132, 244, 62), QColor(76, 146, 255, 84));
    const QString Pressed = C("pressed", QColor(223, 234, 255, 136), QColor(53, 70, 96, 112));
    const QString Popup = C("popup", QColor(249, 251, 255, 238), QColor(25, 33, 47, 226));
    if (Role == QLatin1String("viewport")) {
      return QStringLiteral("\nQWidget[AegisGlassControlRole=\"viewport\"] {"
                            " background: transparent; border: none; }");
    }
    if (Role == QLatin1String("surface")) {
      return QStringLiteral("\nQWidget[AegisGlassControlRole=\"surface\"] {"
                            " background: transparent; border: none; }");
    }
    if (Role == QLatin1String("scroll")) {
      return QStringLiteral("\nQAbstractScrollArea[AegisGlassControlRole=\"scroll\"] {"
                            " background: transparent; }");
    }
    if (Role == QLatin1String("menuHost")) {
      return QStringLiteral("\nQMenu[AegisGlassControlRole=\"menuHost\"] {"
                            " background: transparent; border: none; }");
    }
    if (Role == QLatin1String("menu")) {
      return QStringLiteral(R"QSS(
        QMenu[AegisGlassControlRole="menu"] {
          background: %1; color: %2; border: 1px solid %3; border-top-color: %6; border-radius: 10px;
        }
        QMenu[AegisGlassControlRole="menu"]::item:selected { background: %4; color: %2; border-radius: 6px; }
        QMenu[AegisGlassControlRole="menu"]::item:disabled { color: %5; }
      )QSS").arg(Popup, Text, Border, Selected, Muted, TopRim);
    }
    if (Role == QLatin1String("menuView")) {
      return QStringLiteral(R"QSS(
        QAbstractItemView[AegisGlassControlRole="menuView"] {
          background: %1; alternate-background-color: transparent; color: %2;
          border-color: %3; border-top-color: %7; border-radius: 10px;
        }
        QAbstractItemView[AegisGlassControlRole="menuView"]::item { background: transparent; color: %2; }
        QAbstractItemView[AegisGlassControlRole="menuView"]::item:hover { background: %4; }
        QAbstractItemView[AegisGlassControlRole="menuView"]::item:selected,
        QAbstractItemView[AegisGlassControlRole="menuView"]::item:selected:active {
          background: %5; color: %2;
        }
        QAbstractItemView[AegisGlassControlRole="menuView"]::item:disabled { color: %6; }
      )QSS").arg(Popup, Text, Border, Hover, Selected, Muted, TopRim);
    }
    if (Role == QLatin1String("header")) {
      return QStringLiteral(R"QSS(
        QHeaderView[AegisGlassBound="true"][AegisGlassControlRole="header"] { background: transparent; }
        QHeaderView[AegisGlassBound="true"][AegisGlassControlRole="header"]::section {
          background: %1; color: %2; border: none; border-bottom: 1px solid %3;
        }
        QHeaderView[AegisGlassBound="true"][AegisGlassControlRole="header"]::section:hover { background: %4; }
        QHeaderView[AegisGlassBound="true"][AegisGlassControlRole="header"]::section:checked { background: %4; }
      )QSS").arg(Header, Text, Border, Hover);
    }
    if (Role == QLatin1String("view")) {
      return QStringLiteral(R"QSS(
        QAbstractItemView[AegisGlassControlRole="view"] {
          background: %1; alternate-background-color: transparent; color: %2;
          border-color: %3; gridline-color: %3;
        }
        QAbstractItemView[AegisGlassControlRole="view"]::item { background: transparent; }
        QAbstractItemView[AegisGlassControlRole="view"]::item:alternate { background: transparent; }
        QAbstractItemView[AegisGlassControlRole="view"]::item:hover { background: %4; }
        QAbstractItemView[AegisGlassControlRole="view"]::item:selected { background: %5; color: %2; }
        QAbstractItemView[AegisGlassControlRole="view"] QTableCornerButton::section {
          background: %6; border: none; border-bottom: 1px solid %3;
        }
      )QSS").arg(Table, Text, Border, Hover, Selected, Header);
    }
    if (Role == QLatin1String("embeddedInput")) {
      return QStringLiteral(R"QSS(
        QLineEdit[AegisGlassControlRole="embeddedInput"],
        QLineEdit[AegisGlassControlRole="embeddedInput"]:hover,
        QLineEdit[AegisGlassControlRole="embeddedInput"]:focus {
          background: transparent; border: none; color: %1;
        }
      )QSS").arg(Text);
    }
    if (Role == QLatin1String("button")) {
      return QStringLiteral(R"QSS(
        QAbstractButton[AegisGlassControlRole="button"] {
          background: %1; border-color: %2; border-top-color: %7; color: %3;
        }
        QAbstractButton[AegisGlassControlRole="button"]:hover { background: %4; border-color: %7; }
        QAbstractButton[AegisGlassControlRole="button"]:pressed { background: %5; border-color: %2; }
        QAbstractButton[AegisGlassControlRole="button"]:disabled { background: %1; color: %6; }
      )QSS").arg(Input, Border, Text, Hover, Pressed, Muted, TopRim);
    }
    // Use a property plus the concrete class name so QFluent's own focused
    // LineEdit[transparent=...] selectors cannot outrank the appended rule.
    QStringList Inputs, Hovered, Focused, Disabled;
    for (const char *Class : {"QLineEdit", "QTextEdit", "QPlainTextEdit", "QAbstractSpinBox",
                             "QKeySequenceEdit", "QComboBox", "ComboBox"}) {
      const QString Selector = QString::fromLatin1(Class) + "[AegisGlassControlRole=\"input\"]";
      Inputs << Selector;
      Hovered << Selector + ":hover";
      Focused << Selector + ":focus";
      Disabled << Selector + ":disabled";
    }
    return QStringLiteral("\n%1 { background: %2; color: %3; border-color: %4; border-top-color: %12; }"
                          "\n%5 { background: %6; border-color: %12; }"
                          "\n%7 { background: %8; border-color: %9; }"
                          "\n%10 { background: %2; color: %11; }")
        .arg(Inputs.join(", "), Input, Text, Border, Hovered.join(", "), Hover,
             Focused.join(", "), Focus, Accent)
        .arg(Disabled.join(", "), Muted, TopRim);
  }

  std::shared_ptr<StyleSheetBase> clone() const override {
    return std::make_shared<MaterialStyleSheet>(*this);
  }

private:
  QPointer<QWidget> Target;
};

class LiteralStyleSheet final : public StyleSheetBase {
public:
  explicit LiteralStyleSheet(QString Style) : Style(std::move(Style)) {}
  QString content(Fluent::ThemeMode = Fluent::ThemeMode::AUTO) const override { return Style; }
  std::shared_ptr<StyleSheetBase> clone() const override {
    return std::make_shared<LiteralStyleSheet>(*this);
  }
private:
  QString Style;
};

inline void RefreshControl(QWidget *Widget);

class MaterialBinding final : public QObject {
public:
  explicit MaterialBinding(QWidget *Widget)
      : QObject(Widget), Target(Widget), Suffix(std::make_shared<MaterialStyleSheet>(Widget)) {
    setObjectName("AegisFluentMaterialBinding");
  }

  void Queue(bool Showing = false) {
    if (Queued || Applying || !Target || (!IsGlass(Target) && !GlassApplied))
      return;
    if (Showing && GlassApplied && IsGlass(Target) && Target->styleSheet() == AppliedStyle &&
        SourceAtApply.lock() == StyleSheet::source(Target))
      return;
    Queued = true;
    QTimer::singleShot(0, this, [this] { if (Queued) Refresh(); });
  }

  void Refresh() {
    Queued = false;
    if (!Target || Applying)
      return;
    const bool Active = IsGlass(Target);
    if (!Active && !GlassApplied)
      return;
    const char *Role = ControlRole(Target);
    if (!Role)
      return;
    // Native adapters register on Polish/Show. Do not pre-empt that first
    // registration by making an unpolished editor look already styled.
    if (!StyleSheet::isRegistered(Target) &&
        !Target->testAttribute(Qt::WA_WState_Polished) &&
        QByteArray(Role) != "viewport" && QByteArray(Role) != "surface")
      return;
    Applying = true;
    if (Active)
      for (QWidget *Parent = Target; Parent; Parent = Parent->parentWidget())
        if (!Parent->property("AegisGlassRefreshRequired").toBool())
          Parent->setProperty("AegisGlassRefreshRequired", true);
    Target->setProperty("AegisGlassBound", true);
    Target->setProperty("AegisGlassControlRole", Role);
    if (QByteArray(Role) == "viewport" && Active && !ViewportOverridden) {
      OriginalPalette = Target->palette();
      OriginalExplicitPalette = Target->testAttribute(Qt::WA_SetPalette);
      OriginalResolveMask = OriginalPalette.resolveMask();
      OriginalAutoFill = Target->autoFillBackground();
      OriginalOpaque = Target->testAttribute(Qt::WA_OpaquePaintEvent);
      ViewportOverridden = true;
    }
    const bool Registered = StyleSheet::isRegistered(Target);
    if (Registered && !InspectedCallerStyle) {
      const QString Local = Target->styleSheet();
      if (!Local.isEmpty() && Local != StyleSheet::styleSheet(StyleSheet::source(Target)))
        CallerStyle = std::make_shared<LiteralStyleSheet>(Local);
    }
    InspectedCallerStyle = true;
    if (!Registered)
      StyleSheet::registerWidget(Target, std::make_shared<LiteralStyleSheet>(Target->styleSheet()));
    auto Source = StyleSheet::source(Target);
    // Reattachment also repairs a source replaced by a QFluent re-register.
    // Keep one suffix, and always place it after caller custom rules.
    Source->remove(Suffix);
    if (CallerStyle)
      Source->add(CallerStyle);
    Source->add(Suffix);
    GlassApplied = Active;
    const QString Style = StyleSheet::styleSheet(Source);
    if (Target->styleSheet() != Style)
      Target->setStyleSheet(Style);
    SourceAtApply = Source;
    AppliedStyle = Style;
    if (QByteArray(Role) == "viewport") {
      if (Active) {
        QPalette Transparent = Target->palette();
        Transparent.setColor(QPalette::Window, Qt::transparent);
        Transparent.setColor(QPalette::Base, Qt::transparent);
        Transparent.setColor(QPalette::AlternateBase, Qt::transparent);
        if (Target->palette() != Transparent)
          Target->setPalette(Transparent);
        Target->setAutoFillBackground(false);
        Target->setAttribute(Qt::WA_OpaquePaintEvent, false);
      } else if (ViewportOverridden) {
        if (OriginalExplicitPalette) {
          const QPalette Inherited = Target->parentWidget()
              ? Target->parentWidget()->palette() : QApplication::palette();
          QPalette Restored = OriginalPalette.resolve(Inherited);
          Restored.setResolveMask(OriginalResolveMask);
          Target->setPalette(Restored);
        } else {
          // Clearing the override inherits the current theme, not the palette
          // that happened to be active before glass was enabled.
          Target->setPalette(QPalette{});
        }
        Target->setAutoFillBackground(OriginalAutoFill);
        Target->setAttribute(Qt::WA_OpaquePaintEvent, OriginalOpaque);
        ViewportOverridden = false;
      }
    }
    if (auto *Area = qobject_cast<QAbstractScrollArea *>(Target.data())) {
      if (auto *Viewport = Area->viewport()) {
        Viewport->setProperty("AegisGlassViewport", true);
        RefreshControl(Viewport);
      }
    }
    Applying = false;
  }

private:
  QPointer<QWidget> Target;
  std::shared_ptr<MaterialStyleSheet> Suffix;
  std::shared_ptr<LiteralStyleSheet> CallerStyle;
  std::weak_ptr<StyleSheetCompose> SourceAtApply;
  QString AppliedStyle;
  bool Queued = false, Applying = false, GlassApplied = false;
  bool InspectedCallerStyle = false;
  bool ViewportOverridden = false, OriginalAutoFill = false, OriginalOpaque = false;
  bool OriginalExplicitPalette = false;
  QPalette::ResolveMask OriginalResolveMask = 0;
  QPalette OriginalPalette;
};

inline MaterialBinding *BindingFor(QWidget *Widget, bool Create) {
  if (!Widget)
    return nullptr;
  for (QObject *Child : Widget->children())
    if (Child->objectName() == "AegisFluentMaterialBinding")
      return static_cast<MaterialBinding *>(Child);
  return Create && ControlRole(Widget) ? new MaterialBinding(Widget) : nullptr;
}

inline void RefreshControl(QWidget *Widget) {
  if (!Widget)
    return;
  if (auto *Binding = BindingFor(Widget, IsGlass(Widget)))
    Binding->Refresh();
}

inline void RefreshTree(QWidget *Root) {
  if (!Root || (!IsGlass(Root) && !Root->property("AegisGlassRefreshRequired").toBool()))
    return;
  RefreshControl(Root);
  const auto Children = Root->findChildren<QWidget *>();
  bool StillGlass = IsGlass(Root);
  for (QWidget *Child : Children) {
    RefreshControl(Child);
    StillGlass = StillGlass || IsGlass(Child);
  }
  if (!StillGlass) {
    // An exit from glass receives one restoration pass. Normal windows then
    // stop scheduling full descendant walks on theme/backdrop notifications.
    Root->setProperty("AegisGlassRefreshRequired", false);
    for (QWidget *Child : Children)
      if (Child->property("AegisGlassRefreshRequired").toBool())
        Child->setProperty("AegisGlassRefreshRequired", false);
  }
}

inline void QueueTree(QWidget *Root) {
  if (!Root || Root->property("AegisGlassRefreshQueued").toBool() ||
      (!IsGlass(Root) && !Root->property("AegisGlassRefreshRequired").toBool()))
    return;
  Root->setProperty("AegisGlassRefreshQueued", true);
  const QPointer<QWidget> Guard(Root);
  QTimer::singleShot(0, Root, [Guard] {
    if (!Guard)
      return;
    Guard->setProperty("AegisGlassRefreshQueued", false);
    RefreshTree(Guard);
  });
}

class MaterialFilter final : public QObject {
public:
  explicit MaterialFilter(QObject *Parent) : QObject(Parent) {
    const auto RefreshAll = [] {
      for (QWidget *Window : QApplication::topLevelWidgets())
        QueueTree(Window);
    };
    Theme::onThemeModeChanged(this, [RefreshAll](Fluent::ThemeMode) { RefreshAll(); });
    Theme::onThemeColorChanged(this, [RefreshAll](const QColor &) { RefreshAll(); });
  }

protected:
  bool eventFilter(QObject *Object, QEvent *Event) override {
    auto *Widget = qobject_cast<QWidget *>(Object);
    if (!Widget)
      return false;
    switch (Event->type()) {
    case QEvent::Polish:
    case QEvent::Show:
      if (auto *Binding = BindingFor(Widget, IsGlass(Widget)))
        Binding->Queue(Event->type() == QEvent::Show);
      break;
    case QEvent::ParentChange:
      QueueTree(Widget);
      if (auto *Binding = BindingFor(Widget, IsGlass(Widget))) Binding->Queue();
      break;
    case QEvent::StyleChange:
    case QEvent::PaletteChange:
      if (auto *Binding = BindingFor(Widget, IsGlass(Widget))) Binding->Queue();
      break;
    case QEvent::DynamicPropertyChange: {
      const auto *Change = static_cast<QDynamicPropertyChangeEvent *>(Event);
      if (Change->propertyName() == "ThemeBackdropEffectiveMaterial" ||
          Change->propertyName() == "LiquidGlassDarkMode")
        QueueTree(Widget);
      break;
    }
    default:
      break;
    }
    return false;
  }
};

inline void Install(QApplication &Application) {
  if (Application.property("AegisFluentMaterialInstalled").toBool())
    return;
  Application.setProperty("AegisFluentMaterialInstalled", true);
  Application.installEventFilter(new MaterialFilter(&Application));
}

} // namespace AegisNT::FluentMaterial
