#pragma once
#include <QWidget>
#include <memory>
#include "../../Services/KernelDiagnosticsService.h"
namespace AegisNT {
QWidget* CreateKernelDiagnosticsPage(std::shared_ptr<IKernelDiagnosticsService> Service = {});
void ShowKernelDiagnostics(quint32 Pid, quint32 Tid, int Tab, QWidget* Parent);
}
