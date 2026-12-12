#pragma once
#include <QWidget>
#include <memory>
namespace AegisNT::Workbench { class IMemoryWorkbenchService; void ShutdownMemoryWorkbenchService(); }
namespace AegisNT {
QWidget *CreateMemoryWorkbenchPage(std::shared_ptr<Workbench::IMemoryWorkbenchService> service = {}, const QString &workspaceFile = {});
void ShutdownDebuggerWorkbench();
QWidget *CreateDebugerAnalysisPage();
}
