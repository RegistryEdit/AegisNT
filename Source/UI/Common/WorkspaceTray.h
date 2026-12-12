#pragma once

#include <QSystemTrayIcon>
#include <QTimer>

namespace AegisNT {

inline bool TrayIconReady(const QSystemTrayIcon *Tray) {
  return Tray && Tray->isVisible() && !Tray->geometry().isEmpty();
}

inline void ShowWorkspaceTray(QSystemTrayIcon *Tray, int Attempt = 0) {
  Tray->show();
  const int Delay = Attempt == 0 ? 500 : (Attempt == 1 ? 1000 : 2000);
  QTimer::singleShot(Delay, Tray, [Tray, Attempt] {
    if (!Tray->isVisible() || TrayIconReady(Tray))
      return;
    if (Attempt >= 2) {
      qWarning("AegisNT: Explorer did not confirm the tray icon. Hide will "
               "minimize to the taskbar; Close will close the window.");
      return;
    }
    Tray->hide();
    ShowWorkspaceTray(Tray, Attempt + 1);
  });
}

template <typename WindowType>
bool HideOrMinimize(WindowType *Window, const QSystemTrayIcon *Tray) {
  if (!TrayIconReady(Tray)) {
    Window->showMinimized();
    return false;
  }
  Window->hide();
  return true;
}

}
