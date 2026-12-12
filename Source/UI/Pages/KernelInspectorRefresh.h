#pragma once

#include <QAbstractButton>
#include <QEvent>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QWidget>
#include <atomic>
#include <memory>

// 所有调度均在 GUI 线程运行。单个定时器合并页面/标签页
// 变更，并在刷新按钮禁用时延后请求。
class KernelInspectorRefresh final : public QObject {
public:
  using WorkToken = std::shared_ptr<std::atomic_bool>;

  KernelInspectorRefresh(QWidget *Page, QAbstractButton *Refresh)
      : QObject(Page), Page(Page), Refresh(Refresh), Timer(new QTimer(this)) {
    Timer->setSingleShot(true);
    Page->installEventFilter(this);
    connect(Timer, &QTimer::timeout, this, [this] {
      if (!this->Page || !this->Page->isVisible() || !this->Refresh)
        return;
      if (!this->Refresh->isEnabled()) {
        Timer->start(250);
        return;
      }
      Dispatching = true;
      this->Refresh->click();
      Dispatching = false;
    });
    connect(Refresh, &QAbstractButton::clicked, this, [this] {
      if (!Dispatching) {
        RetriesRemaining = MaxRetries;
        Timer->stop();
      }
    });
  }

  ~KernelInspectorRefresh() override { CancelWork(); }

  // Worker 只读取此令牌，从不读取 QWidget 状态。隐藏页面或
  // 较新的部分请求使查询之间的旧快照无效。
  WorkToken BeginRefresh() {
    CancelWork();
    ActiveWork = std::make_shared<std::atomic_bool>(false);
    return ActiveWork;
  }

  static bool IsCancelled(const WorkToken &Token) {
    return Token && Token->load(std::memory_order_relaxed);
  }

  void RequestRefresh() {
    CancelWork();
    RetriesRemaining = MaxRetries;
    if (Page && Page->isVisible())
      Timer->start(0);
  }

  bool RefreshCompleted(bool Incomplete) {
    if (!Incomplete || !Page || !Page->isVisible())
      return false;
    if (Timer->isActive())
      return true;
    if (RetriesRemaining == 0)
      return false;
    const int DelayMs = 1000 << (MaxRetries - RetriesRemaining);
    --RetriesRemaining;
    Timer->start(DelayMs);
    return true;
  }

protected:
  bool eventFilter(QObject *Watched, QEvent *Event) override {
    if (Watched == Page) {
      if (Event->type() == QEvent::Show)
        RequestRefresh();
      else if (Event->type() == QEvent::Hide) {
        CancelWork();
        Timer->stop();
      }
    }
    return QObject::eventFilter(Watched, Event);
  }

private:
  void CancelWork() {
    if (ActiveWork)
      ActiveWork->store(true, std::memory_order_relaxed);
  }

  static constexpr int MaxRetries = 3;
  QPointer<QWidget> Page;
  QPointer<QAbstractButton> Refresh;
  QTimer *Timer;
  int RetriesRemaining = MaxRetries;
  bool Dispatching = false;
  WorkToken ActiveWork;
};
