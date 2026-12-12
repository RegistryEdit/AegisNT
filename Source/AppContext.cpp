// ============================================================
// 应用上下文的单例实现与事件监听器分发：
// 监听器返回 false 即被移除（一次性监听）。
// ============================================================
#include "AppContext.h"

namespace AegisNT {

AppContext &ApplicationContext() {
  // 有意泄漏的堆单例：DLL 形态常驻宿主进程，进程退出阶段的静态析构
  // 会在此处销毁 Qt 状态（此时 QApplication 已销毁/加载器锁持有中），
  // 触发 abort/fail-fast 并连带宿主崩溃。泄漏后析构永不执行，
  // 进程退出时由操作系统直接回收内存。
  static AppContext *Context = new AppContext;
  return *Context;
}

bool HasPremiumAccess() {
  const auto &Account = ApplicationContext().Account;
  return Account.IsLoggedIn && Account.Premium;
}

void NotifyAccountSessionChanged() {
  auto &Listeners = ApplicationContext().AccountSessionListeners;
  for (auto It = Listeners.begin(); It != Listeners.end();) {
    if ((*It)())
      ++It;
    else
      It = Listeners.erase(It);
  }
}

void NotifyUserTitleChanged(const QString &UserName, const QString &Title) {
  auto &Listeners = ApplicationContext().UserTitleChangedListeners;
  for (auto It = Listeners.begin(); It != Listeners.end();) {
    if ((*It)(UserName, Title))
      ++It;
    else
      It = Listeners.erase(It);
  }
}

} // 命名空间 AegisNT
