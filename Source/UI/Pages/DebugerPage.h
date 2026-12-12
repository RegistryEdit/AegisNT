#pragma once

#include <QWidget>
#include <memory>

namespace AegisNT {
class IKernelDebugService;
// The service belongs to the application. Destroying/hiding this page never
// detaches a target or resumes a stopped debug session.
QWidget *CreateDebugerPage(std::shared_ptr<IKernelDebugService> Service = {},
                          const QString &WorkspaceFile = {});
}
