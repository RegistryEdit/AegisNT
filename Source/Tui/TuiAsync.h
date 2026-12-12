#pragma once
// ============================================================
// TUI 异步与线程桥：工作线程只投递，UI 线程独占页面状态。
// ------------------------------------------------------------
// 与 ZZKEEP0007530000ZZ 页面的模式完全一致：耗时调用在 std::thread 上执行，结果
// 通过投递队列回到 UI 线程。页面绝不在工作线程上碰表格/对话框。
// ============================================================

#include "TuiPlatform.h"

#include <atomic>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>

namespace AegisNT::Tui {

// 线程安全：入队后用 Qt 队列调用唤醒事件循环。
void TuiPost(std::function<void()> Fn);

// 仅 UI 线程：排空投递队列。
void DrainPostedTasks();

// 进行中的异步任务数（状态栏 busy N）。
bool TuiBusy();
int TuiPendingTaskCount();
// 主线程有界等待；处理完成回调，同时保持由当前命令掌管 stdin。
// 返回 false 表示经过 TimeoutMs 后结果仍在加载。
bool WaitForTuiTasks(int TimeoutMs);
bool TuiAsyncBegin();
void TuiAsyncEnd();
void TuiAsyncWorkEnded();
// 在释放驱动/模块依赖项或销毁 Qt 应用程序之前，先 join 已分离的
// 工作线程，并丢弃它们的 UI 回调。
void ShutdownTuiTasks();
struct TuiAsyncWorkGuard {
  ~TuiAsyncWorkGuard() { TuiAsyncWorkEnded(); }
};

// 在后台线程执行 Work，完成后在 ZZKEEP0007540000ZZ 线程回调 ZZKEEP0007540001ZZ。
template <class T>
void TuiAsync(std::function<T()> Work, std::function<void(T)> OnDone) {
  auto Result = std::make_shared<T>();
  if (!TuiAsyncBegin())
    return;
  std::thread([Work = std::move(Work), OnDone = std::move(OnDone), Result] {
    TuiAsyncWorkGuard Guard;
    *Result = Work();
    TuiPost([Result, OnDone = std::move(OnDone)] {
      if (OnDone)
        OnDone(std::move(*Result));
      TuiAsyncEnd();
    });
  }).detach();
}

void TuiAsyncVoid(std::function<void()> Work, std::function<void()> OnDone);

// HTTP：同步阻塞（内部跑 QEventLoop），必须在工作线程调用。
bool HttpPostJson(const QString &Path, const QJsonObject &Body, int TimeoutMs,
                  QJsonObject *Response, QString *Error);
bool HttpGetJson(const QString &Path, const QString &BearerToken,
                 int TimeoutMs, QJsonObject *Response, QString *Error);

} // 命名空间 AegisNT::Tui
