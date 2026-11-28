#include "../Source/UI/Common/Widgets/LiquidGlassFrame.h"
#include "../Source/UI/Common/Widgets/ThemeBackdrop.h"
#include <QApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFontDatabase>
#include <QJsonDocument>
#include <QJsonObject>
#include <QFile>
#include <QLabel>
#include <QKeyEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <iostream>
#include <stdexcept>
#include <vector>

namespace {
void Check(bool Passed, const char *Message) {
  if (!Passed)
    throw std::runtime_error(Message);
}

void CheckShaderBackgrounds(bool Fallback) {
  QWidget Host;
  Host.resize(430, 290);
  Host.show();
  const auto Wait = [](int Ms) {
    QEventLoop Loop;
    QTimer::singleShot(Ms, &Loop, &QEventLoop::quit);
    Loop.exec();
  };
  const auto Sample = [&] {
    QImage Image(Host.size(), QImage::Format_RGB32);
    QPainter Painter(&Image);
    Check(ThemeBackdrop::For(&Host)->Paint(Painter), "theme background missing");
    return Image;
  };
  QImage Previous;
  for (const auto Effect : {ThemeShaders::Style::Aurora, ThemeShaders::Style::Silk,
                            ThemeShaders::Style::Contour}) {
    for (bool Dark : {false, true}) {
      const QColor Base = Dark ? QColor("#182630") : QColor("#f3f4ec");
      const QColor Accent = Dark ? QColor("#92c6a6") : QColor("#35694e");
      const auto Configure = [&](bool Motion) {
        ThemeBackdrop::Configure(&Host, Effect, Dark, Base, Accent, Motion);
      };
      Configure(true);
      const QImage First = Sample();
      Check(First != Previous, "switching shader or mode reused the previous frame");
      QImage Flat(First.size(), First.format());
      Flat.fill(First.pixelColor(0, 0));
      Check(First != Flat, "theme rendered a flat background");
      Wait(220);
      Check((First == Sample()) == Fallback, "unexpected animation or GPU fallback");
      Configure(false);
      const auto Paused = Sample();
      Wait(110);
      Check(Paused == Sample(), "paused background changed");
      Configure(true);
      Host.showMinimized();
      Wait(70);
      const auto Minimized = Sample();
      Wait(110);
      Check(Minimized == Sample(), "minimized window kept animating");
      Host.showNormal();
      Wait(160);
      Check((Minimized == Sample()) == Fallback, "restored background did not resume correctly");
      Previous = Sample();
    }
  }
  ThemeBackdrop::Configure(&Host, ThemeShaders::Style::Plain, false, {}, {}, true);
  Check(!ThemeBackdrop::For(&Host), "old theme retained a shader controller");
  std::cout << "PASS: six shader palettes, pause, minimize, resume and deselect; DPR "
            << Host.devicePixelRatioF() << (Fallback ? " QWidget fallback" : " OpenGL") << '\n';
}

void CheckLightBackdrop() {
  const auto Sample = [](int Gray) {
    QImage Surface(80, 80, QImage::Format_ARGB32_Premultiplied);
    Surface.fill(QColor(Gray, Gray, Gray));
    QPainter Painter(&Surface);
    LiquidGlass::PaintBackdrop(Painter, Surface.rect(), QColor("#F4F6FA"),
                               QColor("#2E6CFF"), false);
    Painter.end();
    return Surface.pixelColor(40, 40);
  };
  const QColor Mid = Sample(185);
  const QColor Bright = Sample(240);
  Check(std::min({Mid.red(), Mid.green(), Mid.blue()}) >= 230,
        "light glass darkened the neutral desktop");
  Check(qGray(Bright.rgb()) - qGray(Mid.rgb()) >= 8,
        "light glass obscured the desktop change");
}

void CheckLightRim(qreal Dpr) {
  LiquidGlass::LensParameters Lens;
  Lens.Size = QSize(240, 64);
  Lens.Dpr = Dpr;
  Lens.Radius = 14;
  Lens.Tint = QColor(255, 255, 255, 48);
  Lens.Accent = QColor("#2E6CFF");
  const QImage Film = LiquidGlass::RenderLens(Lens, {});
  Check(!Film.isNull(), "light glass rim was not rendered");
  QImage Composite(Film.size(), QImage::Format_ARGB32_Premultiplied);
  Composite.setDevicePixelRatio(Dpr);
  Composite.fill(QColor(238, 238, 241));
  QPainter Painter(&Composite);
  Painter.drawImage(QPointF(0, 0), Film);
  Painter.end();
  const auto RimRange = [&](int X) {
    int Low = 255;
    int High = 0;
    for (int Y = 0; Y < qCeil(6 * Dpr); ++Y) {
      const int Value = qGray(Composite.pixel(X, Y));
      Low = std::min(Low, Value);
      High = std::max(High, Value);
    }
    return High - Low;
  };
  Check(RimRange(Composite.width() / 2) >= 15, "light glass rim disappeared on a pale backdrop");
  Check(RimRange(Composite.width() / 8) > RimRange(Composite.width() * 7 / 8) + 2,
        "light glass reflection did not taper along the top edge");
  Check(qGray(Composite.pixel(Composite.width() / 2, Composite.height() / 2)) >= 238,
        "light glass darkened the center of the card");

  QPixmap Wallpaper(360, 100);
  Wallpaper.fill(Qt::blue);
  { QPainter Stripe(&Wallpaper); Stripe.fillRect(85, 0, 275, 100, Qt::red); }
  Lens.Origin = QPoint(80, 12);
  const QImage Bevel = LiquidGlass::RenderLens(Lens, Wallpaper);
  Lens.Origin.setX(40);
  const QImage Flat = LiquidGlass::RenderLens(Lens, Wallpaper);
  Check(!Bevel.isNull() && !Flat.isNull(), "wallpaper refraction was not rendered");
  // 同一壁纸坐标分别位于镜片边缘和平坦区，边缘应折入更多右侧的红色。
  const QColor BentSample = Bevel.pixelColor(qRound(3 * Dpr), qRound(32 * Dpr));
  const QColor FlatSample = Flat.pixelColor(qRound(43 * Dpr), qRound(32 * Dpr));
  Check(BentSample.red() - BentSample.blue() > FlatSample.red() - FlatSample.blue() + 40,
        "light glass bevel did not refract the wallpaper edge");
}

class Scene final : public QWidget {
public:
  bool Dark = false;
  QPixmap Wallpaper;
  QPixmap Background;

  void Prepare(bool IsDark, bool HasWallpaper) {
    Dark = IsDark;
    setProperty("ThemeBackdropEffectiveMaterial", 3);
    setProperty("LiquidGlassDarkMode", Dark);
    setProperty("LiquidGlassHasWallpaper", HasWallpaper);
    qApp->setProperty("ThemeGlassTint", Dark ? QColor(27, 34, 47, 164)
                                            : QColor(248, 251, 255, 146));
    qApp->setProperty("ThemeGlassRadius", 8);
    qApp->setProperty("ThemeGlassAccent", QColor(76, 137, 241));
    const qreal Dpr = devicePixelRatioF();
    Background = QPixmap((QSizeF(size()) * Dpr).toSize());
    Background.setDevicePixelRatio(Dpr);
    Background.fill(Dark ? QColor(18, 24, 35) : QColor(225, 233, 244));
    QPainter Painter(&Background);
    LiquidGlass::PaintBackdrop(Painter, rect(),
                               Dark ? QColor(22, 29, 42) : QColor(238, 242, 249),
                               QColor(76, 137, 241), Dark);
    if (HasWallpaper) {
      QLinearGradient Ribbon(0, 0, width(), height());
      Ribbon.setColorAt(0.0, QColor(92, 146, 214, Dark ? 80 : 95));
      Ribbon.setColorAt(0.55, QColor(117, 172, 179, Dark ? 80 : 95));
      Ribbon.setColorAt(1.0, QColor(155, 119, 194, Dark ? 80 : 95));
      Painter.fillRect(rect(), Ribbon);
      Painter.setPen(QPen(QColor(255, 255, 255, 72), 14));
      for (int X = -400; X < width(); X += 92)
        Painter.drawLine(QPoint(X, height()), QPoint(X + 600, 0));
    }
    Painter.end();
    setProperty("LiquidGlassWallpaper", Background);
    setStyleSheet(QStringLiteral("QLabel { background: transparent; color: %1; }")
                      .arg(Dark ? "#edf2fb" : "#1c293e"));
    LiquidGlass::RefreshSurfaces(this);
    update();
  }
protected:
  void paintEvent(QPaintEvent *) override {
    QPainter Painter(this);
    Painter.drawPixmap(0, 0, Background);
  }
};

QLabel *Label(const QString &Text, int Size, QWidget *Parent) {
  auto *Widget = new QLabel(Text, Parent);
  QFont Font("Segoe UI");
  Font.setPixelSize(Size);
  Widget->setFont(Font);
  return Widget;
}

int MotionBenchmark(const QString &Output) {
  Scene Window;
  Window.resize(1400, 900);
  auto *Sidebar = new LiquidGlassFrame(&Window);
  Sidebar->setObjectName("Sidebar");
  Sidebar->setGeometry(16, 16, 264, 868);
  std::vector<LiquidGlassFrame *> Cards;
  for (int Index = 0; Index < 10; ++Index) {
    auto *Card = new LiquidGlassFrame(&Window);
    Card->setGeometry(312, 24 + Index * 84, 1064, 72);
    Cards.push_back(Card);
  }
  Window.Prepare(false, true);
  Window.show();
  QApplication::processEvents();
  Window.grab();
  const auto Measure = [&](const char *Name, const auto &Change) {
    std::vector<double> Frames;
    for (int Frame = 0; Frame < 48; ++Frame) {
      QElapsedTimer Timer;
      Timer.start();
      Change(Frame);
      Window.grab();
      Frames.push_back(Timer.nsecsElapsed() / 1000000.0);
    }
    std::sort(Frames.begin(), Frames.end());
    QJsonObject Result{{"median_ms", Frames[Frames.size() / 2]},
                       {"p95_ms", Frames[Frames.size() * 95 / 100]},
                       {"worst_ms", Frames.back()}};
    std::cout << Name << ": " << QJsonDocument(Result).toJson(QJsonDocument::Compact).constData() << '\n';
    return Result;
  };
  QJsonObject Report;
  Report["scroll"] = Measure("scroll", [&](int Frame) {
    for (int Index = 0; Index < int(Cards.size()); ++Index)
      Cards[Index]->move(312, 24 + Index * 84 - (Frame % 20) * 3);
  });
  Report["hover"] = Measure("hover", [&](int Frame) {
    QHoverEvent Hover(QEvent::HoverMove, QPointF(80 + Frame * 12, 32),
                       QPointF(80 + Frame * 12, 32), QPointF(68 + Frame * 12, 32));
    QApplication::sendEvent(Cards[4], &Hover);
  });
  Report["resize"] = Measure("resize", [&](int Frame) {
    for (auto *Card : Cards)
      Card->resize(1000 + Frame * 2, 72);
  });
  Report["dpr"] = Window.devicePixelRatioF();
  Report["renderer"] = LiquidGlass::RendererDescription();
  Report["gpu_frames"] = qint64(LiquidGlass::RenderCount());
  QFile File(Output);
  Check(File.open(QIODevice::WriteOnly), "benchmark report open failed");
  File.write(QJsonDocument(Report).toJson(QJsonDocument::Indented));
  return 0;
}
} // namespace

int main(int argc, char **argv) {
  QApplication Application(argc, argv);
  QFontDatabase::addApplicationFont("C:/Windows/Fonts/segoeui.ttf");
  try {
    if (Application.arguments().contains("--benchmark"))
      return MotionBenchmark(Application.arguments().value(1));
    if (Application.arguments().contains("--theme-shaders")) {
      CheckShaderBackgrounds(Application.arguments().contains("--fallback"));
      return 0;
    }
    CheckLightBackdrop();
    const QString Output = argc > 1 ? QString::fromLocal8Bit(argv[1]) : ".";
    QDir().mkpath(Output);
    Scene Window;
    Window.resize(960, 640);
    auto *Sidebar = new LiquidGlassFrame(&Window);
    Sidebar->setObjectName("Sidebar");
    Sidebar->setGeometry(20, 20, 204, 600);
    auto *Nav = new QVBoxLayout(Sidebar);
    Nav->setContentsMargins(20, 22, 20, 22);
    Nav->addWidget(Label("AegisNT", 24, Sidebar));
    Nav->addSpacing(28);
    for (const auto *Name : {"Overview", "Processes", "Network", "Storage", "Settings"}) {
      Nav->addWidget(Label(Name, 15, Sidebar));
      Nav->addSpacing(18);
    }
    Nav->addStretch();
    Nav->addWidget(Label("Liquid glass", 12, Sidebar));
    auto *Title = Label("Appearance", 30, &Window);
    Title->setGeometry(254, 32, 600, 44);
    auto *Subtitle = Label("Soft light. Clear hierarchy. A calmer workspace.", 14, &Window);
    Subtitle->setGeometry(254, 84, 650, 28);
    LiquidGlassFrame *First = nullptr;
    for (int Index = 0; Index < 4; ++Index) {
      auto *Card = new LiquidGlassFrame(&Window);
      Card->setGeometry(254, 136 + Index * 112, 680, 96);
      auto *Layout = new QVBoxLayout(Card);
      Layout->setContentsMargins(22, 18, 22, 18);
      const QStringList Titles{"Background material", "Color and contrast", "Corner radius", "Wallpaper"};
      const QStringList Details{"Liquid glass / refracted rim and frosted center",
                                "Automatic light and dark palettes",
                                "Smooth curvature, precise one-pixel highlights",
                                "Ambient lighting also works without an image"};
      Layout->addWidget(Label(Titles[Index], 16, Card));
      Layout->addWidget(Label(Details[Index], 12, Card));
      if (!First) First = Card;
    }
    Window.ensurePolished();
    Window.setWindowTitle("AegisNT Liquid Glass / QWidget + OpenGL");
    Window.show();
    Application.processEvents();
    const bool SoftwareFallback = Application.arguments().contains("--fallback");
    if (!SoftwareFallback)
      Check(!LiquidGlass::RendererDescription().startsWith("QWidget fallback"),
            "OpenGL renderer unavailable; acceptance must exercise GPU path");
    if (Application.arguments().contains("--preview") || Application.arguments().size() == 1) {
      Window.Prepare(false, true);
      auto *Toggle = new QPushButton("Switch theme", &Window);
      Toggle->setGeometry(758, 42, 170, 34);
      QObject::connect(Toggle, &QPushButton::clicked, &Window, [&] {
        Window.Prepare(!Window.Dark, true);
      });
      Toggle->show();
      QTimer::singleShot(100, &Window, [&] {
        Window.hide();
        Window.showNormal();
      });
      return Application.exec();
    }
    for (bool Dark : {false, true}) {
      for (bool Wallpaper : {false, true}) {
        Window.Prepare(Dark, Wallpaper);
        Application.processEvents();
        const QString Name = QString("glass-%1-%2.png").arg(Dark ? "dark" : "light",
                                                           Wallpaper ? "wallpaper" : "ambient");
        Check(Window.grab().save(QDir(Output).filePath(Name)), "preview image save failed");
      }
    }
    const QImage Initial = First->grab().toImage();
    qApp->setProperty("ThemeGlassTint", QColor(65, 104, 151, 196));
    Check(First->grab().toImage() != Initial, "tint change did not invalidate lens");
    const QImage Rounded = First->grab().toImage();
    qApp->setProperty("ThemeGlassRadius", 0);
    Check(First->grab().toImage() != Rounded, "radius change did not invalidate lens");
    const QImage AtOrigin = First->grab().toImage();
    First->move(First->pos() + QPoint(36, 0));
    if (!SoftwareFallback)
      Check(First->grab().toImage() != AtOrigin, "moving lens did not resample backdrop");
    const QImage WithWallpaper = First->grab().toImage();
    Window.setProperty("LiquidGlassWallpaper", QPixmap());
    if (!SoftwareFallback)
      Check(First->grab().toImage() != WithWallpaper, "clearing wallpaper retained old lens");
    Window.setProperty("ThemeBackdropEffectiveMaterial", 0);
    First->setStyleSheet("QFrame { background: #207040; border: none; }");
    const QColor Flat = First->grab().toImage().pixelColor(First->width() / 2, 4);
    Check(Flat.green() > Flat.red() && Flat.green() > Flat.blue(), "flat theme fallback failed");
    First->setStyleSheet({});
    Window.Prepare(false, false);
    const QImage AmbientAtOrigin = First->grab().toImage();
    First->move(First->pos() + QPoint(24, 0));
    if (!SoftwareFallback)
      Check(First->grab().toImage() != AmbientAtOrigin, "generated ambient backdrop was not sampled");
    auto *Button = new QPushButton("Interaction", First);
    Button->setGeometry(460, 24, 160, 32);
    Button->show();
    bool Clicked = false;
    QObject::connect(Button, &QPushButton::clicked, [&] { Clicked = true; });
    Button->setFocus();
    QKeyEvent Press(QEvent::KeyPress, Qt::Key_Space, Qt::NoModifier);
    QKeyEvent Release(QEvent::KeyRelease, Qt::Key_Space, Qt::NoModifier);
    QApplication::sendEvent(Button, &Press);
    QApplication::sendEvent(Button, &Release);
    Check(Clicked, "glass surface blocked child button interaction");
    const QPixmap DpiRender = First->grab();
    Check(std::abs(DpiRender.width() - First->width() * First->devicePixelRatioF()) <= 1.0,
          "incorrect device pixel ratio");
    const QImage BeforeHover = First->grab().toImage();
    QHoverEvent Hover(QEvent::HoverEnter, QPointF(140, 32), QPointF(140, 32), QPointF(-1, -1));
    QApplication::sendEvent(First, &Hover);
    QEventLoop Wait;
    QTimer::singleShot(300, &Wait, &QEventLoop::quit);
    Wait.exec();
    Check(First->grab().toImage() != BeforeHover, "hover glint did not become visible");
    for (auto *Animation : First->findChildren<QVariantAnimation *>())
      Check(Animation->state() == QAbstractAnimation::Stopped, "hover runs continuously while idle");
    const quint64 CachedFrames = LiquidGlass::RenderCount();
    QElapsedTimer Timer;
    Timer.start();
    for (int Index = 0; Index < 30; ++Index)
      First->grab();
    const qint64 CachedTime = Timer.elapsed();
    Check(LiquidGlass::RenderCount() == CachedFrames, "idle paints rebuilt GPU lens cache");
    QHoverEvent Leave(QEvent::HoverLeave, QPointF(-1, -1), QPointF(-1, -1), QPointF(140, 32));
    QApplication::sendEvent(First, &Leave);
    QTimer::singleShot(300, &Wait, &QEventLoop::quit);
    Wait.exec();
    Check(First->grab().toImage() == BeforeHover, "hover fade retained a stale glint");
    QApplication::sendEvent(First, &Hover);
    First->hide();
    for (auto *Animation : First->findChildren<QVariantAnimation *>())
      Check(Animation->state() == QAbstractAnimation::Stopped, "hidden surface kept hover animation alive");
    if (!SoftwareFallback) {
      CheckLightRim(Window.devicePixelRatioF());
      LiquidGlass::LensParameters Parameters;
      Parameters.Size = QSize(120, 80);
      Parameters.Dpr = Window.devicePixelRatioF();
      Parameters.Radius = 14;
      Parameters.Tint = QColor(245, 250, 255, 146);
      Parameters.Accent = QColor(76, 137, 241);
      const QImage Ambient = LiquidGlass::RenderLens(Parameters, {});
      Check(!Ambient.isNull(), "GPU ambient lens is empty");
      Check(Ambient.pixelColor(0, 0).alpha() == 0, "rounded corner is not transparent");
      const QColor Center = Ambient.pixelColor(Ambient.width() / 2, Ambient.height() / 2);
      Check(Center.alpha() > 60 && Center.alpha() < 160 && Center.red() > 220,
            "premultiplied alpha or translucent tint is incorrect");
      QPixmap Stripes(120, 80);
      Stripes.fill(Qt::red);
      { QPainter Painter(&Stripes); Painter.fillRect(0, 40, 120, 40, Qt::blue); }
      const QImage Refracted = LiquidGlass::RenderLens(Parameters, Stripes);
      const QColor Top = Refracted.pixelColor(Refracted.width() / 2, Refracted.height() / 4);
      const QColor Bottom = Refracted.pixelColor(Refracted.width() / 2, Refracted.height() * 3 / 4);
      Check(Top.red() > Top.blue() && Bottom.blue() > Bottom.red(), "backdrop texture was vertically flipped");
      const QImage Again = LiquidGlass::RenderLens(Parameters, Stripes);
      Check(Again == Refracted, "shared texture cache changed the rendered image");
      QOpenGLContext Other;
      Check(Other.create(), "secondary GL context creation failed");
      QOffscreenSurface Surface;
      Surface.setFormat(Other.format());
      Surface.create();
      Check(Other.makeCurrent(&Surface), "secondary GL context activation failed");
      Parameters.Origin = QPoint(2, 0);
      Check(!LiquidGlass::RenderLens(Parameters, Stripes).isNull(), "secondary-context render failed");
      Check(QOpenGLContext::currentContext() == &Other, "renderer failed to restore caller GL context");
      Other.doneCurrent();
      Check(LiquidGlass::RenderCount() > 0, "tests did not execute OpenGL draws");
    }
    std::cout << "PASS: tint/radius/position/wallpaper/fallback/DPI/hover; 30 cached frames: "
              << CachedTime << " ms; DPR=" << First->devicePixelRatioF()
              << "; renderer=" << LiquidGlass::RendererDescription().toStdString() << '\n';
    return 0;
  } catch (const std::exception &Error) {
    std::cerr << "FAIL: " << Error.what() << '\n';
    return 1;
  }
}
