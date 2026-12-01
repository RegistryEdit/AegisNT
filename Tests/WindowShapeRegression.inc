// Include after IntegrationCheck/IntegrationPumpUntil and the production window.
// Assertions are reported only after restoration because IntegrationCheck exits
// the process on failure instead of unwinding C++ scope guards.
void IntegrationCheckWindowShape(AegisNT::NlWorkspace *View,
                                 const QString &OutputDirectory) {
    IntegrationCheck(View != nullptr, "window shape regression has a workspace");
    const QRect OriginalGeometry = View->geometry();
    const Qt::WindowStates OriginalStates = View->windowStates();
    const bool OriginalVisible = View->isVisible();
    const bool OriginalActive = View->isActive();
    QList<QPair<bool, QByteArray>> Checks;
    const auto Record = [&](bool Passed, const QString &Description) {
        Checks.append({Passed, Description.toUtf8()});
    };
    const auto Restore = [&] {
        View->showNormal();
        View->setGeometry(OriginalGeometry);
        View->setWindowStates(OriginalStates);
        View->setVisible(OriginalVisible);
        if (OriginalActive && OriginalVisible) View->requestActivate();
        View->requestUpdate();
    };
    struct RestoreOnExit {
        std::function<void()> Action;
        ~RestoreOnExit() { if (Action) Action(); }
    } RestoreGuard{Restore};

    Record(QDir().mkpath(OutputDirectory), "window shape screenshot directory is available");
    const auto Capture = [&](const QString &Name, bool Rounded, QSize ExpectedSize = {}) {
        const qint64 PreviousFrame = View->CurrentFrame().cacheKey();
        View->requestUpdate();
        const bool Ready = IntegrationPumpUntil([&] {
            const auto &Frame = View->CurrentFrame();
            const bool StateMatches = Rounded
                ? View->windowStates() == Qt::WindowNoState
                : View->windowStates().testFlag(Qt::WindowMaximized);
            return StateMatches && View->isExposed() &&
                (ExpectedSize.isEmpty() || View->size() == ExpectedSize) &&
                !Frame.isNull() && Frame.cacheKey() != PreviousFrame &&
                Frame.size() == View->size() * View->devicePixelRatio();
        });
        Record(Ready, Name + ": current state and size have a fresh rendered frame");
        if (!Ready) return;

        const QImage Frame = View->CurrentFrame();
        const int W = Frame.width(), H = Frame.height();
        const int LogicalW = View->width(), LogicalH = View->height();
        const qreal ScaleX = qreal(W) / LogicalW, ScaleY = qreal(H) / LogicalH;
        const auto Alpha = [&](int Corner, qreal LogicalX, qreal LogicalY) {
            const int X = std::clamp(int(LogicalX * ScaleX), 0, W - 1);
            const int Y = std::clamp(int(LogicalY * ScaleY), 0, H - 1);
            return qAlpha(Frame.pixel((Corner & 1) ? W - 1 - X : X,
                                      (Corner & 2) ? H - 1 - Y : Y));
        };
        bool CornerCoverage = Frame.hasAlphaChannel();
        bool SmoothCorners = true;
        for (int Corner = 0; Corner < 4; ++Corner) {
            CornerCoverage &= Alpha(Corner, 0, 0) == (Rounded ? 0 : 255) &&
                              Alpha(Corner, 2, 2) == (Rounded ? 0 : 255) &&
                              Alpha(Corner, 12, 12) == 255;
            if (!Rounded) continue;
            bool PartialAlpha = false;
            const int ScanW = std::min(W, int(20 * ScaleX) + 1);
            const int ScanH = std::min(H, int(20 * ScaleY) + 1);
            for (int Y = 0; Y < ScanH && !PartialAlpha; ++Y)
                for (int X = 0; X < ScanW && !PartialAlpha; ++X) {
                    const int A = qAlpha(Frame.pixel((Corner & 1) ? W - 1 - X : X,
                                                    (Corner & 2) ? H - 1 - Y : Y));
                    PartialAlpha = A > 0 && A < 255;
                }
            SmoothCorners &= PartialAlpha;
        }
        Record(CornerCoverage, Name + (Rounded
            ? ": all four corners are transparent with opaque insets"
            : ": maximized corners are fully opaque and square"));
        if (Rounded)
            Record(SmoothCorners, Name + ": each corner contains antialiased alpha coverage");
        Record(qAlpha(Frame.pixel(W / 2, H / 2)) == 255 &&
               qAlpha(Frame.pixel(W / 2, 0)) == 255 &&
               qAlpha(Frame.pixel(W / 2, H - 1)) == 255 &&
               qAlpha(Frame.pixel(0, H / 2)) == 255 &&
               qAlpha(Frame.pixel(W - 1, H / 2)) == 255,
               Name + ": center and straight edges remain opaque");

        const QRegion Mask = View->mask();
        const bool LogicalMaskMatches = Rounded
            ? !Mask.isEmpty() && Mask.boundingRect() == QRect(QPoint(), View->size()) &&
                !Mask.contains(QPoint(0, 0)) && !Mask.contains(QPoint(LogicalW - 1, 0)) &&
                !Mask.contains(QPoint(0, LogicalH - 1)) &&
                !Mask.contains(QPoint(LogicalW - 1, LogicalH - 1)) &&
                Mask.contains(QPoint(LogicalW / 2, LogicalH / 2)) &&
                Mask.contains(QPoint(LogicalW / 2, 0)) &&
                Mask.contains(QPoint(0, LogicalH / 2))
            : Mask.isEmpty();
        Record(LogicalMaskMatches, Name + (Rounded
            ? ": logical input mask excludes corners and includes the window body"
            : ": maximized state removes the logical input mask"));

#ifdef Q_OS_WIN
        // Inspect the applied native region as well as QWindow's requested mask.
        const HWND Handle = reinterpret_cast<HWND>(View->winId());
        HRGN NativeMask = CreateRectRgn(0, 0, 0, 0);
        RECT NativeBounds{};
        bool NativeMatches = NativeMask && IsWindow(Handle) && GetWindowRect(Handle, &NativeBounds);
        if (NativeMatches) {
            const int Kind = GetWindowRgn(Handle, NativeMask);
            const int NativeW = NativeBounds.right - NativeBounds.left;
            const int NativeH = NativeBounds.bottom - NativeBounds.top;
            NativeMatches = Rounded
                ? (Kind == SIMPLEREGION || Kind == COMPLEXREGION) &&
                    !PtInRegion(NativeMask, 0, 0) && !PtInRegion(NativeMask, NativeW - 1, 0) &&
                    !PtInRegion(NativeMask, 0, NativeH - 1) &&
                    !PtInRegion(NativeMask, NativeW - 1, NativeH - 1) &&
                    PtInRegion(NativeMask, NativeW / 2, NativeH / 2)
                : Kind == 0; // GetWindowRgn returns ERROR when no window region is set.
        }
        if (NativeMask) DeleteObject(NativeMask);
        Record(NativeMatches, Name + (Rounded
            ? ": native window region has rounded corners"
            : ": maximized native window region is cleared"));
#endif
        Record(Frame.save(OutputDirectory + "/" + Name + ".png"), Name + ": screenshot saved");
    };

    View->showNormal();
    View->setGeometry(OriginalGeometry);
    Capture("corners-normal", true, OriginalGeometry.size());
    View->showMaximized();
    Capture("corners-max", false);
    View->showNormal();
    View->setGeometry(OriginalGeometry);
    Capture("corners-restored", true, OriginalGeometry.size());
    for (const QSize Size : {QSize(760, 520), QSize(1024, 720), QSize(1600, 1000)}) {
        View->resize(Size);
        Capture(QString("corners-%1x%2").arg(Size.width()).arg(Size.height()), true, Size);
    }

    const qint64 BeforeRestore = View->CurrentFrame().cacheKey();
    Restore();
    const bool Restored = IntegrationPumpUntil([&] {
        return View->geometry() == OriginalGeometry && View->windowStates() == OriginalStates &&
            View->isVisible() == OriginalVisible &&
            (!OriginalVisible || (!View->CurrentFrame().isNull() &&
                View->CurrentFrame().cacheKey() != BeforeRestore &&
                View->CurrentFrame().size() == View->size() * View->devicePixelRatio()));
    });
    RestoreGuard.Action = {};
    Record(Restored, "window shape regression restores original geometry, state and a fresh frame");
    for (const auto &Check : Checks)
        IntegrationCheck(Check.first, Check.second.constData());
}
