#include <QApplication>
#include "../../Source/UI/Common/Widgets/LiquidGlassRenderer.h"
#include <QFile>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSslSocket>
#include <QSvgRenderer>
#include <QWidget>
#include <QWKWidgets/widgetwindowagent.h>
#include <cstdio>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QWidget window;
    QWK::WidgetWindowAgent agent;
    agent.setup(&window);
    window.resize(320, 200);
    window.show();
    app.processEvents();
    const QString icon = QStringLiteral(":/qfluent/images/icons/Accept_black.svg");
    QSvgRenderer renderer(icon);
    QImageReader reader(icon);
    bool sortArrowsValid = true;
    for (const auto *name : {"Down_black.svg", "Up_black.svg", "Down_white.svg", "Up_white.svg"}) {
        QSvgRenderer arrow(QStringLiteral(":/qfluentwidgets/images/table_view/") + QLatin1String(name));
        if (!arrow.isValid())
            sortArrowsValid = false;
    }
    const auto backends = QSslSocket::availableBackends();
    LiquidGlass::LensParameters lens;
    lens.Size = QSize(120, 80);
    lens.Radius = 14;
    lens.Tint = QColor(248, 251, 255, 146);
    lens.Accent = QColor(76, 137, 241);
    const QImage glass = LiquidGlass::RenderLens(lens, {});
    const bool glPassed = !glass.isNull() && glass.pixelColor(0, 0).alpha() == 0
        && LiquidGlass::RenderCount() > 0;
    const bool passed = app.platformName() == QStringLiteral("windows")
        && window.winId() != 0 && QFile::exists(icon) && renderer.isValid()
        && !reader.read().isNull() && backends.contains(QStringLiteral("schannel"))
        && QSslSocket::supportsSsl() && glPassed && sortArrowsValid;
    QJsonObject result{{"passed", passed}, {"platform", app.platformName()},
        {"qfluentResources", QFile::exists(icon)}, {"tableSortArrows", sortArrowsValid}, {"svg", renderer.isValid()},
        {"svgImagePlugin", reader.error() == QImageReader::UnknownError},
        {"tlsBackend", QSslSocket::activeBackend()}, {"tls", QSslSocket::supportsSsl()},
        {"liquidGlassOpenGL", glPassed}, {"glRenderer", LiquidGlass::RendererDescription()}};
    const auto json = QJsonDocument(result).toJson(QJsonDocument::Compact);
    std::fwrite(json.constData(), 1, static_cast<size_t>(json.size()), stdout);
    std::fputc('\n', stdout);
    return passed ? 0 : 1;
}
