#pragma once
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QMap>
#include <QMutex>
#include <QStringList>
#include <QVector>
#include <atomic>
#include <functional>
#include <memory>

namespace AegisNT::Workbench {
using Address = quint64;
struct Target { quint32 pid = 0; quint64 created = 0, generation = 0; int pointerSize = 8; QString name; };
struct Region { Address base = 0, size = 0; quint32 protection = 0, type = 0; bool readable = false, writable = false, executable = false; };
struct Module { QString name, path; Address base = 0, size = 0; };
struct Transfer { QByteArray bytes; QString error; quint64 completed = 0; bool ok() const { return error.isEmpty(); } };
struct Context { quint32 thread = 0; QMap<QString, quint64> registers; };
struct DebugEvent { quint64 sequence = 0, breakpoint = 0; quint32 thread = 0; Address instruction = 0; QString reason; Context context; };
struct Breakpoint { quint64 id = 0; Address address = 0; int kind = 0, length = 1; bool enabled = true, logOnly = false; QString condition; quint64 hits = 0; };

class IMemoryWorkbenchService {
public:
    virtual ~IMemoryWorkbenchService() = default;
    virtual QJsonArray processes(QString &error) = 0;
    virtual bool attach(quint32 pid, QString &error) = 0;
    virtual void detach() = 0;
    virtual Target target() const = 0;
    virtual bool alive() const = 0;
    virtual QVector<Region> regions(QString &error) = 0;
    virtual QVector<Module> modules(QString &error) = 0;
    virtual Transfer read(Address address, quint64 size) = 0;
    virtual Transfer write(Address address, const QByteArray &bytes) = 0;
    virtual Address allocate(quint64 size, Address nearAddress, QString &error) = 0;
    virtual bool release(Address address, QString &error) = 0;
    virtual bool protect(Address address, quint64 size, quint32 protection, quint32 &old, QString &error) = 0;
    virtual bool flush(Address address, quint64 size, QString &error) = 0;
    virtual QJsonObject capabilities() const = 0;
    virtual bool debug(const QString &command, const QJsonObject &args, QString &error) = 0;
    virtual QVector<DebugEvent> takeEvents() = 0;
    virtual QVector<Breakpoint> breakpoints() const = 0;
    virtual Context context() const = 0;
};
std::shared_ptr<IMemoryWorkbenchService> CreateMemoryWorkbenchService();
void ShutdownMemoryWorkbenchService();
// Explicit test adapter: production always selects ZZKEEP0008090000ZZ.
std::shared_ptr<IMemoryWorkbenchService> CreateNativeWorkbenchTestService();

enum class ValueType { U8, U16, U32, U64, Float, Double, String, Unicode, Bytes };
enum class ScanMode { Exact, Between, Greater, Less, Unknown, Changed, Unchanged, Increased, Decreased, IncreasedBy, DecreasedBy };
struct ValueSpec { ValueType type = ValueType::U32; bool hex = false, signedValue = false; int length = 4; };
int Width(const ValueSpec &spec);
QString TypeName(ValueType type);
QByteArray Encode(const QString &text, const ValueSpec &spec, QString &error);
QString Decode(const QByteArray &bytes, const ValueSpec &spec);
bool ParsePattern(const QString &text, QByteArray &bytes, QByteArray &mask, QString &error);
struct ScanRequest { ValueSpec value; ScanMode mode = ScanMode::Exact; QString first, second; Address start = 0, end = ~Address(0); quint32 alignment = 4; bool writableOnly = true, executableOnly = false; bool hexInput = false; };
struct ScanProgress { quint64 bytes = 0, matches = 0; Address address = 0; };
struct ScanRow { Address address; QByteArray previous, current; };
// Fixed-stride disk records; candidate count is independent of ZZKEEP0008100000ZZ row count.
class ScanSession {
public:
    explicit ScanSession(QString directory = {});
    ~ScanSession();
    bool scan(IMemoryWorkbenchService &service, const ScanRequest &request, bool first,
              std::atomic_bool &cancel, const std::function<void(ScanProgress)> &progress, QString &error);
    bool undo();
    void clear();
    quint64 count() const { return Count; }
    QVector<ScanRow> page(quint64 offset, int limit = 500) const;
    ValueSpec spec() const { return Spec; }
    Target target() const { return Identity; }
private:
    QString Directory, Current, Previous;
    quint64 Count = 0, PreviousCount = 0;
    ValueSpec Spec; Target Identity;
};
struct AddressRecord {
    QString id, parent, description, expression, script, scriptKind, hotkey;
    ValueSpec value; QVector<qint64> offsets;
    bool frozen = false, active = false, group = false;
    QByteArray frozenValue;
    QJsonObject preserved;
};
struct Patch { Address address; QByteArray before, after; Target target; };
class Workspace {
public:
    explicit Workspace(std::shared_ptr<IMemoryWorkbenchService> service);
    std::shared_ptr<IMemoryWorkbenchService> service;
    QVector<AddressRecord> records;
    QMap<QString, Address> symbols;
    QMap<QString, QString> bookmarks;
    QVector<Patch> patches;
    Address resolve(QString expression, QString &error, const QVector<qint64> &offsets = {});
    bool patch(Address address, const QByteArray &bytes, QString &error, bool remember = true);
    bool undoPatch(QString &error);
    void tick(QStringList &errors);
    bool loadCt(const QString &path, QString &error);
    bool saveCt(const QString &path, QString &error) const;
    bool load(const QString &path, QString &error);
    bool save(const QString &path, QString &error) const;
};
struct PointerPath { QString root; QVector<qint64> offsets; };
QVector<PointerPath> ScanPointers(Workspace &workspace, Address destination, int depth, quint64 maxOffset,
                                 std::atomic_bool &cancel, QString &error);
QVector<PointerPath> RescanPointers(Workspace &workspace, const QVector<PointerPath> &paths, Address destination);
QJsonArray DescribeStructure(Workspace &workspace, Address address, int size, QString &error);

class ScriptRuntime {
public:
    explicit ScriptRuntime(Workspace &workspace);
    ~ScriptRuntime();
    bool assemble(const QString &source, bool enable, const QString &id, QString &error);
    bool lua(const QString &source, QString &output, QString &error);
    void cancel();
    void tick();
    bool reset(QString *error = nullptr);
    static QByteArray instruction(const QString &source, Address address, int bits, QString &error);
private:
    struct Impl;
    std::unique_ptr<Impl> P;
};
}
