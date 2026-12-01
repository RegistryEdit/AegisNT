// Exercise the actual Overview controller through its ImGui view.
void IntegrationCheckOverviewRendering(AegisNT::NlWorkspace *View,
                                       const QString &OutputDirectory) {
    const QSize OriginalSize = View->size();
    View->resize(1600, 1000);
    View->RequestPage(0, true);
    IntegrationCheck(IntegrationPumpUntil([&] {
        return View->PageBridge()->PageWidget(0) &&
               View->PageBridge()->PageWidget(0)->findChildren<QWidget *>("NlPerformanceCard").size() == 4;
    }), "Overview creates all four production telemetry cards");
    auto *Page = View->PageBridge()->PageWidget(0);
    const auto Cards = Page->findChildren<QWidget *>("NlPerformanceCard");
    IntegrationCheck(IntegrationPumpUntil([&] {
        for (auto *Card : Cards)
            if (Card->findChild<QWidget *>("NlCircularGauge")->property("NlGaugeHistory").toList().size() < 3)
                return false;
        return true;
    }), "visible Overview collects successive real telemetry samples");
    const QPointF WheelPoint(1250, 500);
    const auto Wheel = [&](int Delta) {
        QMouseEvent Move(QEvent::MouseMove, WheelPoint,
                         QPointF(View->mapToGlobal(WheelPoint.toPoint())),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QCoreApplication::sendEvent(View, &Move);
        QWheelEvent Event(WheelPoint, QPointF(View->mapToGlobal(WheelPoint.toPoint())),
                          QPoint(), QPoint(0, Delta), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QCoreApplication::sendEvent(View, &Event);
        WorkspaceFrame();
    };
    Wheel(2400);
    IntegrationCheck(View->CurrentFrame().save(OutputDirectory + "/overview-home.png"),
                     "Overview introduction and real artwork captured");
    const auto DashboardsVisible = [&] {
        for (const char *Name : {"CPU", "Memory", "Disk", "Network"})
            if (!WorkspaceItems.contains(QString("##dashboard-toggle-") + Name)) return false;
        return WorkspaceItems.value("##dashboard-toggle-CPU").top() > 150 &&
               WorkspaceItems.value("##dashboard-toggle-Network").top() + 238 < View->height() - 25;
    };
    for (int I = 0; I < 35 && !DashboardsVisible(); ++I) Wheel(-120);
    IntegrationCheck(DashboardsVisible(), "four live dashboards fit in the scrolled Overview without clipped values");
    IntegrationCheck(View->CurrentFrame().save(OutputDirectory + "/overview-telemetry.png"),
                     "live rates, usage, histories and dashboard icons captured");

    const auto CpuToggle = WorkspaceItems.value("##dashboard-toggle-CPU");
    const auto MemoryToggle = WorkspaceItems.value("##dashboard-toggle-Memory");
    const float CardWidth = float(MemoryToggle.left() - CpuToggle.left() - 12);
    const auto Scale = View->CurrentFrame().width() / qreal(View->width());
    QList<QImage> IconImages;
    for (const char *Name : {"CPU", "Memory", "Disk", "Network"}) {
        const auto Toggle = WorkspaceItems.value(QString("##dashboard-toggle-") + Name);
        const QRect Rect(qRound((Toggle.left() + 42 - CardWidth + 20) * Scale),
                         qRound((Toggle.top() + 5) * Scale), qRound(18 * Scale), qRound(18 * Scale));
        const auto Icon = View->CurrentFrame().copy(Rect);
        int ColoredPixels = 0;
        for (int Y = 0; Y < Icon.height(); ++Y)
            for (int X = 0; X < Icon.width(); ++X) {
                const auto Color = Icon.pixelColor(X, Y);
                if (Color.blue() > 130 && Color.blue() > Color.red() + 60) ++ColoredPixels;
            }
        IntegrationCheck(ColoredPixels > 4, "each telemetry header contains a visible rendered icon");
        IconImages.append(Icon);
    }
    IntegrationCheck(IconImages[0] != IconImages[1] && IconImages[1] != IconImages[2] && IconImages[2] != IconImages[3],
                     "telemetry headers preserve distinct CPU, memory, disk and network icons");
    QJsonArray Samples;
    for (auto *Card : Cards) {
        const auto Title = Card->findChild<QLabel *>("NlDashboardTitle")->text();
        auto *Gauge = Card->findChild<QWidget *>("NlCircularGauge");
        Samples.append(QJsonObject{{"title", Title}, {"mode", Gauge->property("NlGaugeMode").toString()},
            {"value", Gauge->property("NlGaugeValue").toString()},
            {"secondary", Gauge->property("NlGaugeSecondaryValue").toString()},
            {"available", Gauge->property("NlGaugeAvailable").toBool()},
            {"intervalMs", Gauge->property("NlGaugeSampleIntervalMs").toLongLong()},
            {"detail", Card->findChild<QLabel *>("NlDashboardPrimary")->text()}});
        if (Title == "Network")
            IntegrationCheck(Gauge->property("NlGaugeMode").toString() == "rate" &&
                             Gauge->property("NlGaugePercent").toInt() == -1,
                             "live network view has rate units and no invented utilization percentage");
        if (Title == "Disk") {
            const auto Directory = QueryWindowsVolumePath();
            const QStorageInfo SystemVolume(Directory);
            IntegrationCheck(!Directory.isEmpty() &&
                Card->findChild<QLabel *>("NlDashboardPrimary")->text().contains(QDir::toNativeSeparators(SystemVolume.rootPath())),
                "disk dashboard reports the Windows installation volume");
        }
    }
    QFile Report(OutputDirectory + "/overview-live-samples.json");
    IntegrationCheck(Report.open(QIODevice::WriteOnly), "live telemetry evidence file opened");
    Report.write(QJsonDocument(Samples).toJson());

    WorkspaceClick(View, WorkspaceControl("##dashboard-toggle-CPU"));
    IntegrationCheck(IntegrationPumpUntil([&] {
        return std::all_of(Cards.cbegin(), Cards.cend(), [](QWidget *Card) {
            return !Card->property("NlDashboardExpanded").toBool();
        });
    }), "dashboard chevron folds all cards through the production callback");
    // Folding reduces the scroll range. Find the real expand control again.
    for (int I = 0; I < 20 && !WorkspaceItems.contains("##dashboard-toggle-CPU"); ++I) Wheel(120);
    WorkspaceClick(View, WorkspaceControl("##dashboard-toggle-CPU"));
    IntegrationCheck(IntegrationPumpUntil([&] {
        return std::all_of(Cards.cbegin(), Cards.cend(), [](QWidget *Card) {
            return Card->property("NlDashboardExpanded").toBool();
        });
    }), "dashboard chevron restores all live bodies");
    View->resize(760, 720);
    WorkspaceFrame();
    IntegrationCheck(View->CurrentFrame().save(OutputDirectory + "/overview-narrow.png"),
                     "narrow Overview captured after responsive reflow");
    View->resize(OriginalSize);
    View->RequestPage(0);
    WorkspaceFrame();
}
