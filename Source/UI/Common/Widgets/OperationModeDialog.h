#pragma once
#include "../../../Models/OperationModels.h"
#include <QFluent/Dialog/MessageBoxBase.h>
#include <QFluent/ComboBox.h>
#include <functional>

namespace AegisNT {
// 实际 QFluent 模态对话框。控件保存稳定的模式 ID，而非分派索引。
class OperationModeDialog final : public MessageBoxBase {
public:
    using Submit = std::function<void(const OperationSelection &)>;
    OperationModeDialog(QWidget *Parent, OperationSpec Spec, Submit OnSubmit);
};
}
