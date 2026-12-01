#include <QApplication>
#include <QFile>
#include <QDir>
#include <QTemporaryDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QFontDatabase>
#include <QUuid>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QKeyEvent>
#include <QtTest/QTest>
#include <QFluent/ComboBox.h>
#include <QFluent/LineEdit.h>
#include <QFluent/Label.h>
#include <QFluent/ScrollArea.h>
#include "../Source/Services/FileOperationService.h"
#include "../Source/UI/Common/Widgets/OperationModeDialog.h"
#include "../Source/UI/Common/RuntimeLanguage.h"
#include "../Source/AppContext.h"
#include "../Source/Services/SystemOperations.h"
#include "../Source/Services/MemoryScan.h"
#include "../Source/Services/ModuleManifest.h"
#include "../Source/Services/EventTimeline.h"
#include <Windows.h>
#include "../Platform/FileOperationProtocol.h"
#include "../Bin/OperationTests/OriginalDialogLayouts.h"
#include <iostream>

static int Checks = 0;
static void Check(bool Value, const char *What) {
    ++Checks;
    if (!Value) { std::cerr << "FAIL: " << What << '\n'; std::exit(1); }
}
static void Write(const QString &Path, const QByteArray &Data = "fixture") {
    QFile F(Path); Check(F.open(QIODevice::WriteOnly) && F.write(Data) == Data.size(), "write fixture");
}
int main(int argc, char **argv) {
    QApplication App(argc, argv);
    const int FontId = QFontDatabase::addApplicationFont("C:/Windows/Fonts/segoeui.ttf");
    QFontDatabase::addApplicationFont("C:/Windows/Fonts/msyh.ttc");
    if (FontId >= 0) App.setFont(QFont(QFontDatabase::applicationFontFamilies(FontId).first(), 10));
    QPalette Palette = App.palette();
    Palette.setColor(QPalette::WindowText, DialogFixtures::KTextPrimary);
    Palette.setColor(QPalette::PlaceholderText, DialogFixtures::KTextMuted);
    App.setPalette(Palette);
    using namespace AegisNT;
    AegisFileRequest Request{};
    Request.Version = AegisFileProtocolVersion; Request.Size = sizeof(Request) + 8;
    Request.PathBytes = 8; Request.Method = AegisFileDisposition;
    Check(AegisValidateFileRequest(Request, Request.Size), "valid request");
    for (unsigned I = 0; I < sizeof(Request) + 8; ++I)
        Check(!AegisValidateFileRequest(Request, I), "truncated input rejected");
    auto Invalid = Request; Invalid.PathBytes = 9; Check(!AegisValidateFileRequest(Invalid, Invalid.Size), "odd UTF16 length");
    Invalid = Request; Invalid.Version++; Check(!AegisValidateFileRequest(Invalid, Invalid.Size), "unknown version");
    Invalid = Request; Invalid.Flags = 0x80000000; Check(!AegisValidateFileRequest(Invalid, Invalid.Size), "unknown flags");
    Invalid = Request; Invalid.Method = 99; Check(!AegisValidateFileRequest(Invalid, Invalid.Size), "unknown method");
    Invalid = Request; Invalid.Reserved = 1; Check(!AegisValidateFileRequest(Invalid, Invalid.Size), "reserved bits");
    Check(FileLongPath({}).isEmpty(), "empty path");
    Check(FileLongPath(QString("a") + QChar(0)).isEmpty(), "NUL path");
    Check(FileNtPath("C:\\one").startsWith("\\??\\C:\\"), "NT path conversion");
    OperationSpec Spec{"test", "Operation mode regression", "Execute", {"temporary fixture"},
        {{"available", "Available mode", "Description", true, {}, {{"value", "Value", "Required", false, true, {}}}},
         {"unavailable", "Unavailable mode", "", false, "Driver not loaded", {}}}};
    QWidget Parent; Parent.resize(1000, 760); Parent.show();
    int Submitted = 0;
    auto *Dialog = new OperationModeDialog(&Parent, Spec, [&](const OperationSelection &S) { ++Submitted; Check(S.ModeId == "available", "stable ID"); });
    Dialog->open(); QTest::qWait(50);
    auto *Choice = Dialog->findChild<ComboBox *>("OperationMode");
    Check(Choice && Choice->currentIndex() == -1 && !Dialog->yesButton()->isEnabled(), "no default selection");
    Check(Dialog->viewLayout()->contentsMargins() == QMargins(28, 26, 28, 32), "Terminate dialog content margins");
    Check(Choice->width() == 360 && !Dialog->findChild<QWidget *>("OperationTargets"), "compact operation selector without target textbox");
    Check(Dialog->findChild<QWidget *>("OperationParameters")->isHidden(), "empty parameter area takes no space");
    Check(!(Choice->model()->index(1,0).flags() & Qt::ItemIsEnabled), "unavailable row disabled");
    Choice->setCurrentIndex(0); QTest::qWait(20);
    Check(!Dialog->yesButton()->isEnabled(), "required parameter enforced");
    auto *Input = Dialog->findChild<LineEdit *>("value"); Check(Input != nullptr, "parameter created");
    Check(Dialog->findChild<QWidget *>("OperationParameters")->isVisible(), "selected mode parameters visible");
    Input->setText("ready"); Check(Dialog->yesButton()->isEnabled(), "valid parameter enables submit");
    ApplicationContext().ActiveLanguage = "zh_CN";
    QTest::qWait(400);
    Parent.grab().save(QCoreApplication::applicationDirPath() + "/operation-dialog.png");
    Dialog->yesButton()->click(); Dialog->yesButton()->click(); QTest::qWait(600);
    Check(Submitted == 1, "single submission despite duplicate clicks");
    auto *Cancel = new OperationModeDialog(&Parent, Spec, [&](const OperationSelection &) { ++Submitted; });
    Cancel->open(); QTest::qWait(20); Cancel->cancelButton()->click(); QTest::qWait(350);
    Check(Submitted == 1, "cancellation never submits");
    auto *Transient = new QWidget; Transient->resize(900, 760); Transient->show();
    auto *Delayed = new OperationModeDialog(Transient, Spec, [&](const OperationSelection &) { ++Submitted; });
    Delayed->open(); QTest::qWait(300);
    Delayed->findChild<ComboBox *>("OperationMode")->setCurrentIndex(0);
    Delayed->findChild<LineEdit *>("value")->setText("ready");
    Delayed->yesButton()->click(); delete Transient; QTest::qWait(400);
    Check(Submitted == 1, "destroyed owner suppresses delayed callback");
    OperationSpec SelectSpec{"choice", "Choice", "Apply", {}, {{"select", "Select", {}, true, {}, {{"view", "View", {}, false, true, "64", {"32", "64"}}}}}};
    Check(!ValidateOperationSelection(SelectSpec, {"select", {{"view", "invalid"}}}).isEmpty(), "unknown choice rejected");
    Check(ValidateOperationSelection(SelectSpec, {"select", {{"view", "32"}}}).isEmpty(), "explicit choice accepted");
    Parent.resize(860, 640);
    auto *Dense = new OperationModeDialog(&Parent, DescribeSystemOperation("network", true), [](const OperationSelection &) {});
    Dense->open(); Dense->findChild<ComboBox *>("OperationMode")->setCurrentIndex(3); QTest::qWait(400);
    Check(Dense->centerWidget()->height() <= Parent.height(), "dense QFluent form fits small window height");
    const int DenseHeight = Dense->centerWidget()->height();
    Parent.grab().save(QCoreApplication::applicationDirPath() + "/operation-dialog-dense.png");
    Dense->findChild<ComboBox *>("OperationMode")->setCurrentIndex(-1); QTest::qWait(100);
    Check(Dense->findChild<QWidget *>("OperationParameters")->isHidden() && Dense->centerWidget()->height() < DenseHeight, "clearing dense selection shrinks dialog");
    Check(!Dense->yesButton()->isEnabled(), "cleared selection cannot submit stale parameters");
    Dense->reject(); QTest::qWait(300);

    auto *FileDialog = new OperationModeDialog(&Parent, FileOperations().Describe({"C:/test/example.txt"}, true), [](const OperationSelection &) {});
    FileDialog->open(); QTest::qWait(300);
    FileDialog->findChild<ComboBox *>("OperationMode")->setCurrentIndex(0); QTest::qWait(100);
    Parent.grab().save(QCoreApplication::applicationDirPath() + "/operation-dialog-file.png");
    Check(FileDialog->centerWidget()->height() < 400, "file deletion remains a compact choice dialog");
    const int ParameterHeight = FileDialog->findChild<QWidget *>("OperationParameters")->height();
    FileDialog->findChild<ComboBox *>("OperationMode")->setCurrentIndex(6); QTest::qWait(100);
    Check(FileDialog->findChild<QWidget *>("OperationParameters")->isHidden(), "quarantine has no leftover delete options");
    FileDialog->findChild<ComboBox *>("OperationMode")->setCurrentIndex(0); QTest::qWait(100);
    Check(FileDialog->findChild<QWidget *>("OperationParameters")->height() == ParameterHeight, "parameter geometry restored after mode change");
    QKeyEvent Escape(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
    QApplication::sendEvent(FileDialog, &Escape); QTest::qWait(300);
    Check(Submitted == 1, "Escape never submits");

    DialogFixtures::Layouts Reference;
    Reference.resize(860, 640); Reference.show();
    auto *Terminate = Reference.Terminate(); Terminate->show(); QTest::qWait(300);
    Reference.grab().save(QCoreApplication::applicationDirPath() + "/dialog-terminate-reference.png");
    std::cout << "Terminate reference size: " << Terminate->centerWidget()->width() << "x" << Terminate->centerWidget()->height() << '\n';
    Check(Terminate->viewLayout()->contentsMargins() == QMargins(28, 26, 28, 32), "production Terminate spacing matches new compact selector");
    Terminate->cancelButton()->click(); QTest::qWait(300);
    for (auto *Original : {Reference.LoadDriver(), Reference.Firewall()}) {
        QPointer<QDialog> Guard(Original);
        Original->show(); QTest::qWait(100);
        Check(!qobject_cast<MessageBoxBase *>(Original) && Original->isWindow(), "original form remains an independent QDialog");
        if (Original->windowTitle() == "Add Firewall Rule") {
            for (auto *Mode : Original->findChildren<ComboBox *>())
                Check(Mode->currentIndex() == 0 && !Mode->currentText().isEmpty(), "original firewall form has visible explicit defaults");
        }
        PushButton *CancelButton = nullptr;
        for (auto *Button : Original->findChildren<PushButton *>()) {
            if (Button->text() == "Cancel") CancelButton = Button;
            if (Button->isVisible())
                Check(Original->rect().contains(QRect(Button->mapTo(Original, QPoint()), Button->size())), "original form buttons fit inside dialog");
        }
        Original->grab().save(QCoreApplication::applicationDirPath() + "/dialog-original-" + Original->windowTitle().replace(' ', '-') + ".png");
        Check(CancelButton != nullptr, "original form has a cancel action");
        CancelButton->click(); QTest::qWait(100);
        Check(Guard.isNull(), "original dialog cancel closes and releases form");
    }
    Reference.hide();

    QTemporaryDir Temp; Check(Temp.isValid(), "fixture directory");
    auto &Service = FileOperations();
    QString Path = Temp.filePath("normal.txt"); Write(Path);
    auto Details = Service.Inspect(Path, true);
    Check(Details.Succeeded && Details.Data.value("sha256").toString().size() == 64, "metadata hash");
    OperationTask Delete("test delete"); Service.Execute({Path}, {"win32", {}}, Delete); Delete.Finish();
    Check(!QFile::exists(Path) && Delete.Snapshot().Failed == 0, "standard delete");
    Path = Temp.filePath("readonly.txt"); Write(Path);
    SetFileAttributesW(reinterpret_cast<LPCWSTR>(Path.utf16()), FILE_ATTRIBUTE_READONLY);
    OperationTask ReadOnly("readonly rejection"); Service.Execute({Path}, {"win32", {}}, ReadOnly); ReadOnly.Finish();
    Check(QFile::exists(Path) && ReadOnly.Snapshot().Failed == 1, "readonly preserved without opt-in");
    OperationTask ReadOnlyOpt("readonly opt-in"); Service.Execute({Path}, {"win32", {{"readonly", true}}}, ReadOnlyOpt); ReadOnlyOpt.Finish();
    Check(!QFile::exists(Path), "explicit readonly delete");
    const QString Folder = Temp.filePath("tree"); QDir().mkpath(Folder); Write(Folder + "/child.txt");
    OperationTask NonRecursive("nonrecursive"); Service.Execute({Folder}, {"win32", {}}, NonRecursive); NonRecursive.Finish();
    Check(QFile::exists(Folder + "/child.txt") && NonRecursive.Snapshot().Failed == 1, "no implicit recursion");
    OperationTask Recursive("recursive"); Service.Execute({Folder}, {"win32", {{"recursive", true}}}, Recursive); Recursive.Finish();
    Check(!QFile::exists(Folder) && Recursive.Snapshot().Completed == 2, "postorder recursion");
    QString LongDir = Temp.path();
    for (int I = 0; I < 5; ++I) LongDir += "/" + QString(55, QChar('a' + I));
    Check(QDir().mkpath(LongDir), "long directory fixture");
    const QString LongFile = LongDir + "/long.txt"; Write(LongFile);
    OperationTask LongTask("long path deletion"); Service.Execute({LongFile}, {"win32", {}}, LongTask); LongTask.Finish();
    Check(LongFile.size() > MAX_PATH && !QFile::exists(LongFile) && LongTask.Snapshot().Failed == 0, "extended-length deletion");
    const QString LinkTarget = Temp.filePath("link-target.txt"), HardLink = Temp.filePath("hardlink.txt"); Write(LinkTarget, "preserved");
    Check(CreateHardLinkW(reinterpret_cast<LPCWSTR>(HardLink.utf16()), reinterpret_cast<LPCWSTR>(LinkTarget.utf16()), nullptr), "hardlink fixture");
    OperationTask HardLinkTask("hardlink deletion"); Service.Execute({HardLink}, {"win32", {}}, HardLinkTask); HardLinkTask.Finish();
    Check(!QFile::exists(HardLink) && QFile::exists(LinkTarget), "deleting hardlink preserves other name");
    const QString LinkDirectory = Temp.filePath("directory-link"), TargetDirectory = Temp.filePath("link-destination");
    QDir().mkpath(TargetDirectory); Write(TargetDirectory + "/keep.txt");
    if (CreateSymbolicLinkW(reinterpret_cast<LPCWSTR>(LinkDirectory.utf16()), reinterpret_cast<LPCWSTR>(TargetDirectory.utf16()), SYMBOLIC_LINK_FLAG_DIRECTORY | 2)) {
        OperationTask LinkTask("reparse deletion"); Service.Execute({LinkDirectory}, {"win32", {{"recursive", true}}}, LinkTask); LinkTask.Finish();
        Check(!QFileInfo::exists(LinkDirectory) && QFile::exists(TargetDirectory + "/keep.txt"), "recursive deletion never follows final directory link");
    } else std::cout << "SKIP directory symlink fixture: Windows error " << GetLastError() << '\n';
    Path = Temp.filePath("quarantine.txt"); Write(Path);
    OperationTask Quarantine("quarantine"); Service.Execute({Path}, {"quarantine", {}}, Quarantine); Quarantine.Finish();
    const auto QR = Quarantine.Snapshot().Results.first();
    Check(QR.Succeeded && !QFile::exists(Path) && QFile::exists(QR.FinalPath), "quarantine preserves content");
    Write(Path, "conflicting replacement");
    OperationTask Conflict("restore conflict"); Service.Restore(QR.Data.value("manifest").toString(), Conflict); Conflict.Finish();
    Check(Conflict.Snapshot().Failed == 1 && QFile::exists(QR.FinalPath), "restore never overwrites replacement");
    QFile::remove(Path);
    OperationTask Restore("restore"); Service.Restore(QR.Data.value("manifest").toString(), Restore); Restore.Finish();
    Check(Restore.Snapshot().Failed == 0 && QFile::exists(Path), "restore identity");
    OperationTask Cancelled("cancelled"); Cancelled.Cancel(); Service.Execute({Path}, {"win32", {}}, Cancelled); Cancelled.Finish();
    Check(QFile::exists(Path) && Cancelled.Snapshot().State == "Cancelled", "cancel skips files");
    Check(Service.Inspect(Path, true, &Cancelled).Win32Error == ERROR_CANCELLED, "cancelled inspection skips hash");
    Check(Service.Occupants(Path, &Cancelled).Win32Error == ERROR_CANCELLED, "cancelled occupant query skips OS calls");
    OperationTask Empty("empty path"); Service.Execute({QString()}, {"win32", {}}, Empty); Empty.Finish();
    Check(Empty.Snapshot().Failed == 1, "empty target rejected");
    Check(ExportOperationLog(Delete.Snapshot().Id, Temp.filePath("export.jsonl")).isEmpty(), "durable log export");
    for (int I = 0; I < 100 && OperationTasks().isEmpty(); ++I) QTest::qWait(20);
    Check(!OperationTasks().isEmpty(), "persisted history reload");
    const QJsonObject Before{{"domain", "process"}, {"machine", "fixture"}, {"parameters", QJsonObject{}},
        {"records", QJsonArray{QJsonObject{{"key", "17:100"}, {"pid", 17}}}}};
    auto After = Before; After["records"] = QJsonArray{QJsonObject{{"key", "17:200"}, {"pid", 17}}};
    const auto Diff = CompareSystemSnapshots(Before, After);
    Check(Diff.value("added").toArray().size() == 1 && Diff.value("removed").toArray().size() == 1 && Diff.value("modified").toArray().isEmpty(), "PID reuse is exit plus new process");
    After["machine"] = "different"; Check(CompareSystemSnapshots(Before, After).contains("error"), "different machine comparison rejected");
    Check(CompareSystemSnapshots(Diff, Before).contains("error"), "diff cannot masquerade as snapshot");
    After = Before; After["parameters"] = QJsonObject{{"source", "pageTables"}};
    Check(CompareSystemSnapshots(Before, After).contains("error"), "table/native source mismatch rejected");
    const auto Regions = CollectSystemSnapshot("memory", {{"pid", QString::number(GetCurrentProcessId())}});
    Check(!Regions.value("records").toArray().isEmpty() && !Regions.value("records").toArray().first().toObject().contains("error"), "memory region capture");
    const QString Raw = Temp.filePath("range.bin"); Write(Raw, QByteArray(8192, 'x'));
    const QString Exported = Temp.filePath("range.out");
    OperationTask RangeTask("fixture range export");
    auto Range = SystemDetail::ExportDiskRange({"range", {{"path", Raw}, {"offset", "1024"}, {"length", "4096"}, {"output", Exported}}}, RangeTask);
    Check(Range.Succeeded && QFileInfo(Exported).size() == 4096, "exact range export");
    Check(Range.Data.value("sha256").toString() == QString::fromLatin1(QCryptographicHash::hash(QByteArray(4096, 'x'), QCryptographicHash::Sha256).toHex()), "range SHA256");
    Range = SystemDetail::ExportDiskRange({"range", {{"path", Raw}, {"offset", "0"}, {"length", "4096"}, {"output", Exported}}}, RangeTask);
    Check(!Range.Succeeded, "range output overwrite rejected");
    const QString RegSub = "Software\\AegisNT_Regression_" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    HKEY RegistryKey = nullptr;
    Check(RegCreateKeyExW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(RegSub.utf16()), 0, nullptr, 0, KEY_ALL_ACCESS | KEY_WOW64_64KEY, nullptr, &RegistryKey, nullptr) == ERROR_SUCCESS, "registry fixture key");
    DWORD RegValue = 41; Check(RegSetValueExW(RegistryKey, L"counter", 0, REG_DWORD, reinterpret_cast<BYTE *>(&RegValue), sizeof(RegValue)) == ERROR_SUCCESS, "registry fixture value");
    const auto RegistrySnapshot = CollectSystemSnapshot("registry", {{"path", "HKCU\\" + RegSub}, {"view", "64"}});
    QString ArtifactError; const auto RegistryBackup = WriteSystemArtifact("registry", RegistrySnapshot, &ArtifactError);
    Check(!RegistryBackup.isEmpty(), "registry backup serialization");
    RegValue = 99; RegSetValueExW(RegistryKey, L"counter", 0, REG_DWORD, reinterpret_cast<BYTE *>(&RegValue), sizeof(RegValue));
    OperationTask RegistryTask("registry restore fixture");
    const auto RegistryRestored = SystemDetail::RestoreRegistry({"restore", {{"input", RegistryBackup}}}, RegistryTask);
    DWORD RegBytes = sizeof(RegValue); RegQueryValueExW(RegistryKey, L"counter", nullptr, nullptr, reinterpret_cast<BYTE *>(&RegValue), &RegBytes);
    Check(RegistryRestored.Succeeded && RegValue == 41, "registry restore exact bytes");
    auto BadRegistry = RegistrySnapshot; auto BadRows = BadRegistry.value("records").toArray();
    auto BadRow = BadRows[0].toObject(); BadRow["security"] = "invalid SDDL"; BadRows[0] = BadRow; BadRegistry["records"] = BadRows;
    const auto BadBackup = WriteSystemArtifact("registry", BadRegistry, &ArtifactError);
    RegValue = 72; RegSetValueExW(RegistryKey, L"counter", 0, REG_DWORD, reinterpret_cast<BYTE *>(&RegValue), sizeof(RegValue));
    const auto InvalidSecurity = SystemDetail::RestoreRegistry({"restore", {{"input", BadBackup}, {"security", true}}}, RegistryTask);
    RegBytes = sizeof(RegValue); RegQueryValueExW(RegistryKey, L"counter", nullptr, nullptr, reinterpret_cast<BYTE *>(&RegValue), &RegBytes);
    Check(!InvalidSecurity.Succeeded && RegValue == 72, "invalid security rejected before value mutation");
    const auto ValidSecurity = SystemDetail::RestoreRegistry({"restore", {{"input", RegistryBackup}, {"security", true}}}, RegistryTask);
    Check(ValidSecurity.Succeeded, "registry owner/group/DACL restore read-back");
    RegCloseKey(RegistryKey);
    Check(RegDeleteKeyExW(HKEY_CURRENT_USER, reinterpret_cast<LPCWSTR>(RegSub.utf16()), KEY_WOW64_64KEY, 0) == ERROR_SUCCESS, "registry fixture cleanup");
    const auto BadFirewall = SystemDetail::ManageFirewall({"configure", {{"name", ""}}}, RangeTask);
    Check(!BadFirewall.Succeeded, "invalid firewall rule rejected before WFP mutation");
    const QJsonObject ServiceConfig{{"name", "fixture"}, {"start", 3}, {"delayed", false}, {"failureActions", QJsonArray{QJsonObject{{"type", 1}, {"delay", 1000}}}}, {"resetSeconds", 86400}, {"command", ""}, {"rebootMessage", ""}};
    Check(SystemDetail::ValidateServiceRestore(ServiceConfig).isEmpty(), "complete service restore validation");
    auto BadService = ServiceConfig; BadService["failureActions"] = QJsonArray{QJsonObject{{"type", 1}, {"delay", -1}}};
    Check(!SystemDetail::ValidateServiceRestore(BadService).isEmpty(), "negative recovery delay rejected before mutation");
    BadService = ServiceConfig; BadService["failureActions"] = QJsonArray{QJsonObject{{"type", 7}, {"delay", 0}}};
    Check(!SystemDetail::ValidateServiceRestore(BadService).isEmpty(), "invalid recovery action rejected before mutation");
    const QString Package = Temp.filePath("package"); QDir().mkpath(Package);
    const QString Module = Package + "/module.dll"; Write(Module); Write(Package + "/dependency.dll", "dep");
    QJsonObject Manifest; QString ManifestError;
    Check(ValidateModuleManifest(Module, Manifest, ManifestError) && Manifest.value("legacy").toBool(), "legacy module accepted without manifest");
    QJsonObject ManifestInput{{"schemaVersion", 1}, {"architecture", "x64"}, {"dependencies", QJsonArray{QJsonObject{{"path", "dependency.dll"}, {"sha256", QString::fromLatin1(QCryptographicHash::hash("dep", QCryptographicHash::Sha256).toHex())}}}}};
    Write(Module + ".manifest.json", QJsonDocument(ManifestInput).toJson());
    Check(ValidateModuleManifest(Module, Manifest, ManifestError), "dependency hash and path validated");
    ManifestInput["dependencies"] = QJsonArray{QJsonObject{{"path", "../range.bin"}}};
    Write(Module + ".manifest.json", QJsonDocument(ManifestInput).toJson());
    Check(!ValidateModuleManifest(Module, Manifest, ManifestError), "manifest dependency escape rejected");
    QVector<int> Pattern; QString PatternError;
    Check(ParseMemoryPattern("01 ?? ff", Pattern, PatternError) && MemoryPatternMatches(QByteArray::fromHex("01aaff"), Pattern), "wildcard pattern parsing/matching");
    Check(!MemoryPatternMatches(QByteArray::fromHex("02aaff"), Pattern), "pattern mismatch rejected");
    Check(!ParseMemoryPattern("?? ??", Pattern, PatternError), "all-wildcard scan rejected");
    auto *Memory = static_cast<unsigned char *>(VirtualAlloc(nullptr, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    Check(Memory != nullptr, "memory fixture allocated"); memcpy(Memory, "ABCD", 4);
    MEMORY_BASIC_INFORMATION Mbi{}; VirtualQuery(Memory, &Mbi, sizeof(Mbi));
    MemoryScanSnapshot Prior; Prior.Pid = GetCurrentProcessId(); Prior.Created = ProcessCreationTime(Prior.Pid); Prior.Width = 4;
    Prior.Hits.append({quint64(Memory), quint64(Mbi.BaseAddress), Mbi.Protect, Mbi.Type, "ABCD"});
    OperationTask ScanTask("memory refinement fixture");
    auto Scan = ScanProcessMemory(Prior.Pid, "unchanged", {}, Prior, ScanTask);
    Check(Scan.Error.isEmpty() && Scan.Snapshot.Hits.size() == 1, "unchanged refinement retains equal bytes");
    Memory[0] = 'Z'; Scan = ScanProcessMemory(Prior.Pid, "changed", {}, Prior, ScanTask);
    Check(Scan.Error.isEmpty() && Scan.Snapshot.Hits.size() == 1 && Scan.Snapshot.Hits[0].Bytes == "ZBCD", "changed refinement updates sample");
    Scan = ScanProcessMemory(Prior.Pid, "match", "5a 42 ?? 44", Prior, ScanTask);
    Check(Scan.Error.isEmpty() && Scan.Snapshot.Hits.size() == 1, "new pattern refinement");
    Prior.Created++; Scan = ScanProcessMemory(Prior.Pid, "changed", {}, Prior, ScanTask);
    Check(!Scan.Error.isEmpty(), "memory refinement rejects PID reuse");
    VirtualFree(Memory, 0, MEM_RELEASE);
    auto Timeline = std::make_shared<EventTimeline>(2); Timeline->Push({{"kind", "event"}}); Timeline->Push({{"kind", "event"}}); Timeline->Push({{"kind", "bookmark"}});
    quint64 Cursor = 0; const auto Events = Timeline->ReadAfter(Cursor);
    Check(Events.size() == 3 && Events[0].toObject().value("kind") == "gap" && Cursor == 3, "timeline retention emits explicit gap");
    Check(Timeline->ReadAfter(Cursor).isEmpty(), "timeline cursor avoids duplicate replay");
    OperationTask TimelineTask("timeline fixture"); RecordEventTimeline(Timeline, 1, TimelineTask);
    Check(TimelineTask.Snapshot().Results.first().Succeeded, "timeline JSONL recording");
    const auto ArchivedEvents = ReadSystemArtifact(TimelineTask.Snapshot().Results.first().FinalPath, &ArtifactError);
    Check(ArchivedEvents.value("domain") == "monitor" && ArchivedEvents.value("records").toArray().size() == 3, "recorded JSONL reloads for offline replay");
    const auto Threads = CollectSystemSnapshot("thread", {{"pid", QString::number(GetCurrentProcessId())}});
    bool FoundThread = false;
    for (const auto &V : Threads.value("records").toArray()) if (V.toObject().value("tid").toInteger() == GetCurrentThreadId()) FoundThread = !V.toObject().value("creationTime").toString().isEmpty();
    Check(FoundThread, "thread capture includes creation identity");
    TimelineTask.Finish(); ScanTask.Finish(); RegistryTask.Finish(); RangeTask.Finish();
    std::cout << Checks << " operation assertions passed\n";
    return 0;
}
