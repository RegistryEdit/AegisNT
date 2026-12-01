#pragma once
#include "../../Services/MemoryRange.h"
#include <QMap>
#include <QWidget>
#include <array>

class QComboBox;
class QLineEdit;
class QTableWidget;
class QPushButton;
class QLabel;
class QDialog;
class QPlainTextEdit;

namespace AegisNT {
class MemoryRangeEditor final : public QWidget {
public:
    explicit MemoryRangeEditor(MemoryRange::KernelReader reader, QWidget *parent);
    QWidget *viewer() const { return viewer_; }
    bool processId(quint32 &pid) const;
    bool kernel() const;
    bool startAddress(quint64 &address) const;
    quint64 revision() const { return revision_; }
    bool openHit(quint32 pid, quint64 address, int width);
    std::function<void()> onTargetChanged;
    std::function<void()> showViewer;
private:
    struct Inputs {
        int space, method;
        QString pid, first, last;
        bool operator==(const Inputs &) const = default;
    };
    Inputs inputs() const;
    void setInputs(const Inputs &);
    void inputsChanged();
    bool discard();
    void readFirst();
    void loadPage(MemoryRange::Target target, MemoryRange::Range range, quint64 base,
                  bool keepLock = false, QString notice = {});
    void flip(bool forward);
    void render();
    void buttons();
    void listing();
    void commit(bool rollback);
    void editByte(int row, int column);
    MemoryRange::KernelReader reader_;
    QWidget *viewer_;
    QComboBox *space_, *method_, *machine_;
    QLineEdit *pid_, *first_, *last_;
    QPushButton *previous_, *next_, *unlock_, *write_, *rollback_, *assembly_;
    QLabel *status_, *caption_;
    QTableWidget *grid_;
    QDialog *window_;
    QPlainTextEdit *instructions_;
    Inputs accepted_{};
    MemoryRange::Snapshot page_;
    QByteArray staged_;
    QVector<MemoryRange::Transaction> history_;
    QMap<quint64, std::array<QByteArray, 2>> prefixes_;
    quint64 revision_ = 0, request_ = 0;
    bool unlocked_ = false;
};
}
