// ============================================================
// 快照实验室页：捕获/持久化/比对进程、驱动、回调三套快照，
// 差异以表格与 JSON 展示，可导入导出。
// ============================================================
namespace SnapshotModel {
struct SnapshotDriverState {
  bool AegisCoreAvailable = false;
  bool AegisSentinelAvailable = false;
};

struct SnapshotMeta {
  int SchemaVersion = 2;
  QString CapturedAtUtc;
  QString MachineName;
  QString WindowsVersion;
  QString AppVersion;
  SnapshotDriverState DriverState;
};

struct ProcessSnapshotEntry {
  quint32 Pid = 0;
  quint32 ParentPid = 0;
  QString ImageName;
  QString ImagePath;
  quint64 Eprocess = 0;
  bool Ppl = false;
  quint32 SessionId = 0;
  quint32 ThreadCount = 0;
  quint32 HandleCount = 0;
  QString CreateTime;
};

struct DriverSnapshotEntry {
  QString ServiceName;
  QString DisplayName;
  QString ImagePath;
  quint64 Base = 0;
  quint32 Size = 0;
  quint32 StartType = 0;
  quint32 State = 0;
  quint64 DriverObject = 0;
};

struct CallbackSnapshotEntry {
  QString Type;
  quint32 Flags = 0;
  quint64 Address = 0;
  QString ModuleName;
  QString SourceName;
};

struct SnapshotDocument {
  SnapshotMeta Meta;
  std::vector<ProcessSnapshotEntry> Processes;
  std::vector<DriverSnapshotEntry> Drivers;
  std::vector<CallbackSnapshotEntry> Callbacks;
  QJsonObject Collections;
  QString Source;
  QString LoadPath;
  QString WarningText;
};

struct DiffRow {
  QString Category;
  QString State;
  QString Key;
  QString PrimaryName;
  QString Summary;
  QStringList ChangedFields;
  QJsonObject OldValue;
  QJsonObject NewValue;
};

struct DiffStats {
  int Added = 0;
  int Removed = 0;
  int Modified = 0;
  int Warnings = 0;
};

struct SnapshotDiffResult {
  std::vector<DiffRow> Processes;
  std::vector<DiffRow> Drivers;
  std::vector<DiffRow> Callbacks;
  DiffStats ProcessStats;
  DiffStats DriverStats;
  DiffStats CallbackStats;
  QJsonObject CollectionDiffs;
  QStringList Warnings;
};

struct CaptureResult {
  SnapshotDocument Document;
  bool ProcessOk = false;
  bool DriverOk = false;
  bool CallbackOk = false;
  QStringList Failures;
};

enum class SlotKind { A, B };
enum class DiffCategory { Process, Driver, Callback };

// 前置声明（保持源码顺序，以下函数互相调用）。
QString BuildSummary(const QJsonObject &OldObject,
                     const QJsonObject &NewObject,
                     const QStringList &Preferred,
                     QStringList *ChangedFields);
QString JsonValueText(const QJsonValue &Value);

    QString DescribeCallbackType(ULONG Type) {
      switch (Type) {
      case CALLBACK_TYPE_OB_PROCESS:
        return "ObProcess";
      case CALLBACK_TYPE_OB_THREAD:
        return "ObThread";
      case CALLBACK_TYPE_REGISTRY:
        return "Registry";
      case CALLBACK_TYPE_FLT_PRE_CREATE:
        return "FltCreate";
      case CALLBACK_TYPE_FLT_PRE_SET_INFORMATION:
        return "FltSetInfo";
      case CALLBACK_TYPE_FLT_PRE_WRITE:
        return "FltWrite";
      case CALLBACK_TYPE_FLT_PRE_READ:
        return "FltRead";
      case CALLBACK_TYPE_FLT_PRE_QUERY_INFORMATION:
        return "FltQueryInfo";
      case CALLBACK_TYPE_FLT_PRE_DIRECTORY_CONTROL:
        return "FltDirCtrl";
      case CALLBACK_TYPE_FLT_PRE_CLEANUP:
        return "FltCleanup";
      case CALLBACK_TYPE_FLT_PRE_CLOSE:
        return "FltClose";
      case CALLBACK_TYPE_FLT_POST_CREATE:
        return "FltPostCreate";
      case CALLBACK_TYPE_FLT_POST_READ:
        return "FltPostRead";
      case CALLBACK_TYPE_FLT_POST_QUERY_INFORMATION:
        return "FltPostQuery";
      case CALLBACK_TYPE_FLT_POST_SET_INFORMATION:
        return "FltPostSet";
      case CALLBACK_TYPE_FLT_POST_DIRECTORY_CONTROL:
        return "FltPostDir";
      case CALLBACK_TYPE_FLT_POST_WRITE:
        return "FltPostWrite";
      case CALLBACK_TYPE_FLT_POST_CLEANUP:
        return "FltPostCleanup";
      case CALLBACK_TYPE_FLT_POST_CLOSE:
        return "FltPostClose";
      case CALLBACK_TYPE_PS_PROCESS_NOTIFY:
        return "PsProcess";
      case CALLBACK_TYPE_PS_THREAD_NOTIFY:
        return "PsThread";
      case CALLBACK_TYPE_PS_IMAGE_NOTIFY:
        return "PsImage";
      case CALLBACK_TYPE_BUGCHECK:
        return "BugCheck";
      case CALLBACK_TYPE_BUGCHECK_REASON:
        return "BugChkReason";
      case CALLBACK_TYPE_SHUTDOWN:
        return "Shutdown";
      default:
        return QString("Unknown(%1)").arg(Type);
      }
    }

    QString FormatPointer(quint64 Value) {
      if (Value == 0)
        return "0x0";
      return QString("0x%1")
          .arg(Value, sizeof(quintptr) * 2, 16, QLatin1Char('0'))
          .toUpper();
    }

    QString FormatFileTimeUtc(const FILETIME &FileTime) {
      if (FileTime.dwLowDateTime == 0 && FileTime.dwHighDateTime == 0)
        return {};
      ULARGE_INTEGER Value{};
      Value.LowPart = FileTime.dwLowDateTime;
      Value.HighPart = FileTime.dwHighDateTime;
      const qint64 UnixMs =
          static_cast<qint64>((Value.QuadPart - 116444736000000000ULL) / 10000);
      return QDateTime::fromMSecsSinceEpoch(UnixMs, Qt::UTC).toString(
          Qt::ISODate);
    }

    bool QueryProcessHandleCountValue(DWORD Pid, quint32 &Value) {
      Value = 0;
      HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
      if (!Process)
        return false;
      DWORD Count = 0;
      const bool Ok = GetProcessHandleCount(Process, &Count) != FALSE;
      CloseHandle(Process);
      if (Ok)
        Value = Count;
      return Ok;
    }

    QString QueryProcessImagePath(DWORD Pid) {
      QString Result;
      HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
      if (!Process)
        return Result;
      std::vector<WCHAR> Buffer(32768);
      DWORD Length = static_cast<DWORD>(Buffer.size());
      if (QueryFullProcessImageNameW(Process, 0, Buffer.data(), &Length))
        Result = QDir::toNativeSeparators(
            QString::fromWCharArray(Buffer.data(), Length));
      CloseHandle(Process);
      return Result;
    }

    QString QueryProcessCreateTime(DWORD Pid) {
      HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, Pid);
      if (!Process)
        return {};
      FILETIME CreateTime{}, ExitTime{}, KernelTime{}, UserTime{};
      const BOOL Ok = GetProcessTimes(Process, &CreateTime, &ExitTime,
                                      &KernelTime, &UserTime);
      CloseHandle(Process);
      return Ok ? FormatFileTimeUtc(CreateTime) : QString();
    }

    SnapshotMeta BuildSnapshotMeta() {
      SnapshotMeta Meta;
      Meta.SchemaVersion = 2;
      Meta.CapturedAtUtc = QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
      Meta.MachineName = QSysInfo::machineHostName();
      Meta.WindowsVersion = QueryWindowsVersionText();
      Meta.AppVersion = KApplicationVersion;
      Meta.DriverState.AegisCoreAvailable =
          G_DeviceHandle != INVALID_HANDLE_VALUE ||
          IsDriverServiceRunning(L"Ring0Core");
      Meta.DriverState.AegisSentinelAvailable =
          IsDriverServiceRunning(L"Ring0Core");
      return Meta;
    }

    std::vector<ProcessSnapshotEntry>
    CaptureProcesses(bool &Success, QStringList &Warnings) {
      std::vector<ProcessSnapshotEntry> Entries;
      std::vector<PROCESS_ENUM_ENTRY> DriverEntries;
      Success = EnumProcessEntries(DriverEntries) && !DriverEntries.empty();
      if (Success) {
        for (const PROCESS_ENUM_ENTRY &Entry : DriverEntries) {
          ProcessSnapshotEntry Row;
          Row.Pid = Entry.ProcessId;
          Row.ParentPid = Entry.ParentPid;
          Row.ThreadCount = Entry.ThreadCount;
          Row.SessionId = Entry.SessionId;
          DWORD UserSessionId = 0;
          if (ProcessIdToSessionId(Row.Pid, &UserSessionId))
            Row.SessionId = UserSessionId;
          Row.ImageName = Entry.ImageName[0]
                              ? QString::fromWCharArray(Entry.ImageName)
                              : "Unknown";
          Row.ImagePath = QueryProcessImagePath(Row.Pid);
          if (!Row.ImagePath.isEmpty()) {
            const QString FileName = QFileInfo(Row.ImagePath).fileName();
            if (!FileName.isEmpty())
              Row.ImageName = FileName;
          }
          Row.Eprocess = Entry.ObjectAddress;
          Row.Ppl = Entry.IsPplProtected != FALSE;
          QueryProcessHandleCountValue(Row.Pid, Row.HandleCount);
          Row.CreateTime = QueryProcessCreateTime(Row.Pid);
          Entries.push_back(std::move(Row));
        }
      } else {
        HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        if (Snapshot == INVALID_HANDLE_VALUE) {
          Warnings.append("Process capture failed: Toolhelp snapshot unavailable.");
          return Entries;
        }
        PROCESSENTRY32W Entry{sizeof(Entry)};
        if (!Process32FirstW(Snapshot, &Entry)) {
          CloseHandle(Snapshot);
          Warnings.append(
              "Process capture failed: Unable to enumerate Toolhelp processes.");
          return Entries;
        }
        do {
          ProcessSnapshotEntry Row;
          Row.Pid = Entry.th32ProcessID;
          Row.ParentPid = Entry.th32ParentProcessID;
          Row.ThreadCount = Entry.cntThreads;
          DWORD SessionId = 0;
          ProcessIdToSessionId(Row.Pid, &SessionId);
          Row.SessionId = SessionId;
          Row.ImageName = QString::fromWCharArray(Entry.szExeFile);
          Row.ImagePath = QueryProcessImagePath(Row.Pid);
          QueryProcessHandleCountValue(Row.Pid, Row.HandleCount);
          Row.CreateTime = QueryProcessCreateTime(Row.Pid);
          Entries.push_back(std::move(Row));
        } while (Process32NextW(Snapshot, &Entry));
        CloseHandle(Snapshot);
        Warnings.append(
            "Process snapshot used Toolhelp fallback. EPROCESS and PPL may be unavailable.");
      }
      std::stable_sort(Entries.begin(), Entries.end(),
                       [](const ProcessSnapshotEntry &Left,
                          const ProcessSnapshotEntry &Right) {
                         return Left.Pid < Right.Pid;
                       });
      return Entries;
    }

    std::vector<DriverSnapshotEntry>
    CaptureDrivers(bool &Success, QStringList &Warnings) {
      std::vector<DriverSnapshotEntry> Result;
      DRIVER_ENUM_HEADER Header{};
      std::vector<DRIVER_ENUM_ENTRY> Entries;
      Success = QueryDriverEntries(Entries, &Header);
      if (!Success) {
        if (Header.NtStatus != 0 || !Entries.empty())
          Success = true;
        else {
          Warnings.append(QString("Driver capture failed: %1")
                              .arg(DescribeWin32ErrorMessage(G_LastAegisCoreError)));
          return Result;
        }
      }
      for (const DRIVER_ENUM_ENTRY &Entry : Entries) {
        DriverSnapshotEntry Row;
        Row.ServiceName = QString::fromWCharArray(Entry.ServiceName);
        Row.DisplayName = QString::fromWCharArray(Entry.DisplayName);
        Row.ImagePath =
            NormalizeUserDriverPath(QString::fromWCharArray(Entry.ImagePath));
        Row.Base = Entry.ImageBase;
        Row.Size = Entry.ImageSize;
        Row.StartType = Entry.StartType;
        Row.State = Entry.State;
        Row.DriverObject = Entry.DriverObject;
        Result.push_back(std::move(Row));
      }
      std::stable_sort(Result.begin(), Result.end(),
                       [](const DriverSnapshotEntry &Left,
                          const DriverSnapshotEntry &Right) {
                         return Left.ServiceName.compare(Right.ServiceName,
                                                         Qt::CaseInsensitive) < 0;
                       });
      return Result;
    }

    std::vector<CallbackSnapshotEntry>
    CaptureCallbacks(bool &Success, QStringList &Warnings) {
      std::vector<CallbackSnapshotEntry> Rows;
      DWORD BytesReturned = 0;
      ULONG Count = 0;
      Success = SendIoctlWithOutput(IOCTL_ENUM_CALLBACKS, nullptr, 0, &Count,
                                    sizeof(Count), &BytesReturned) != FALSE;
      if (!Success) {
        Warnings.append(QString("Callback capture failed: %1")
                            .arg(DescribeWin32ErrorMessage(G_LastAegisCoreError)));
        return Rows;
      }
      if (Count == 0)
        return Rows;
      const DWORD Size =
          sizeof(CALLBACK_ENUM_OUTPUT) + (Count - 1) * sizeof(CALLBACK_ENTRY);
      std::vector<BYTE> Buffer(Size);
      auto *Output = reinterpret_cast<PCALLBACK_ENUM_OUTPUT>(Buffer.data());
      ZeroMemory(Output, Size);
      Success = SendIoctlWithOutput(IOCTL_ENUM_CALLBACKS, nullptr, 0, Output,
                                    Size, &BytesReturned) != FALSE;
      if (!Success) {
        Warnings.append(QString("Callback capture failed: %1")
                            .arg(DescribeWin32ErrorMessage(G_LastAegisCoreError)));
        return Rows;
      }
      for (ULONG Index = 0; Index < Output->Count; ++Index) {
        const CALLBACK_ENTRY &Entry = Output->Entries[Index];
        CallbackSnapshotEntry Row;
        Row.Type = DescribeCallbackType(Entry.Type);
        Row.Flags = Entry.Flags;
        Row.Address = Entry.Address;
        Row.ModuleName = Entry.ModuleName[0]
                             ? QString::fromWCharArray(Entry.ModuleName)
                             : QString();
        Row.SourceName = Entry.SourceName[0]
                             ? QString::fromWCharArray(Entry.SourceName)
                             : QString();
        Rows.push_back(std::move(Row));
      }
      std::stable_sort(Rows.begin(), Rows.end(),
                       [](const CallbackSnapshotEntry &Left,
                          const CallbackSnapshotEntry &Right) {
                         if (Left.Type.compare(Right.Type, Qt::CaseInsensitive) !=
                             0) {
                           return Left.Type.compare(Right.Type,
                                                    Qt::CaseInsensitive) < 0;
                         }
                         return Left.Address < Right.Address;
                       });
      return Rows;
    }

    CaptureResult CaptureSnapshotDocument() {
      CaptureResult Result;
      Result.Document.Meta = BuildSnapshotMeta();
      Result.Document.Source = "live";
      Result.Document.Processes =
          CaptureProcesses(Result.ProcessOk, Result.Failures);
      Result.Document.Drivers =
          CaptureDrivers(Result.DriverOk, Result.Failures);
      Result.Document.Callbacks =
          CaptureCallbacks(Result.CallbackOk, Result.Failures);
      for (const auto &Domain : {QString("service"), QString("window"), QString("network")})
        Result.Document.Collections[Domain] = AegisNT::CollectSystemSnapshot(Domain);
      Result.Document.WarningText = Result.Failures.join('\n');
      return Result;
    }

    QJsonObject ToJson(const SnapshotMeta &Meta) {
      QJsonObject Object;
      Object.insert("SchemaVersion", Meta.SchemaVersion);
      Object.insert("CapturedAtUtc", Meta.CapturedAtUtc);
      Object.insert("MachineName", Meta.MachineName);
      Object.insert("WindowsVersion", Meta.WindowsVersion);
      Object.insert("AppVersion", Meta.AppVersion);
      QJsonObject DriverState;
      DriverState.insert("AegisCoreAvailable", Meta.DriverState.AegisCoreAvailable);
      DriverState.insert("AegisSentinelAvailable",
                         Meta.DriverState.AegisSentinelAvailable);
      Object.insert("DriverState", DriverState);
      return Object;
    }

    QJsonObject ToJson(const ProcessSnapshotEntry &Entry) {
      QJsonObject Object;
      Object.insert("Pid", static_cast<int>(Entry.Pid));
      Object.insert("ParentPid", static_cast<int>(Entry.ParentPid));
      Object.insert("ImageName", Entry.ImageName);
      Object.insert("ImagePath", Entry.ImagePath);
      Object.insert("Eprocess", FormatPointer(Entry.Eprocess));
      Object.insert("Ppl", Entry.Ppl);
      Object.insert("SessionId", static_cast<int>(Entry.SessionId));
      Object.insert("ThreadCount", static_cast<int>(Entry.ThreadCount));
      Object.insert("HandleCount", static_cast<int>(Entry.HandleCount));
      Object.insert("CreateTime", Entry.CreateTime);
      return Object;
    }

    QJsonObject ToJson(const DriverSnapshotEntry &Entry) {
      QJsonObject Object;
      Object.insert("ServiceName", Entry.ServiceName);
      Object.insert("DisplayName", Entry.DisplayName);
      Object.insert("ImagePath", Entry.ImagePath);
      Object.insert("Base", FormatPointer(Entry.Base));
      Object.insert("Size", static_cast<int>(Entry.Size));
      Object.insert("StartType", static_cast<int>(Entry.StartType));
      Object.insert("State", static_cast<int>(Entry.State));
      Object.insert("DriverObject", FormatPointer(Entry.DriverObject));
      return Object;
    }

    QJsonObject ToJson(const CallbackSnapshotEntry &Entry) {
      QJsonObject Object;
      Object.insert("Type", Entry.Type);
      Object.insert("Flags", static_cast<int>(Entry.Flags));
      Object.insert("Address", FormatPointer(Entry.Address));
      Object.insert("ModuleName", Entry.ModuleName);
      Object.insert("SourceName", Entry.SourceName);
      return Object;
    }

    QString ProcessKey(const ProcessSnapshotEntry &Entry) {
      return QString::number(Entry.Pid) + "|" + (Entry.CreateTime.isEmpty()
          ? "unknown:" + FormatPointer(Entry.Eprocess) : Entry.CreateTime);
    }

    QString DriverKey(const DriverSnapshotEntry &Entry) {
      const QString Name = Entry.ServiceName.trimmed();
      if (!Name.isEmpty())
        return Name.toCaseFolded();
      return Entry.ImagePath.trimmed().toCaseFolded();
    }

    QString CallbackKey(const CallbackSnapshotEntry &Entry) {
      return Entry.Type.toCaseFolded() + "|" + FormatPointer(Entry.Address);
    }

    QString ProcessSummary(const QJsonObject &OldObject,
                                  const QJsonObject &NewObject,
                                  QStringList *ChangedFields = nullptr) {
      const QStringList Preferred{"ImagePath", "Ppl", "HandleCount",
                                  "ThreadCount", "Eprocess"};
      return BuildSummary(OldObject, NewObject, Preferred, ChangedFields);
    }

    QString DriverSummary(const QJsonObject &OldObject,
                                 const QJsonObject &NewObject,
                                 QStringList *ChangedFields = nullptr) {
      const QStringList Preferred{"Base", "Size", "State", "ImagePath",
                                  "DriverObject"};
      return BuildSummary(OldObject, NewObject, Preferred, ChangedFields);
    }

    QString CallbackSummary(const QJsonObject &OldObject,
                                   const QJsonObject &NewObject,
                                   QStringList *ChangedFields = nullptr) {
      const QStringList Preferred{"Flags", "ModuleName", "SourceName"};
      return BuildSummary(OldObject, NewObject, Preferred, ChangedFields);
    }

    QString BuildSummary(const QJsonObject &OldObject,
                                const QJsonObject &NewObject,
                                const QStringList &Preferred,
                                QStringList *ChangedFields = nullptr) {
      QStringList Changes;
      QStringList Changed;
      for (const QString &Field : Preferred) {
        const QJsonValue OldValue = OldObject.value(Field);
        const QJsonValue NewValue = NewObject.value(Field);
        if (OldValue != NewValue) {
          Changed.append(Field);
          Changes.append(QString("%1: %2 -> %3")
                             .arg(Field, JsonValueText(OldValue),
                                  JsonValueText(NewValue)));
        }
      }
      for (auto It = NewObject.begin(); It != NewObject.end(); ++It) {
        if (Preferred.contains(It.key()))
          continue;
        const QJsonValue OldValue = OldObject.value(It.key());
        if (OldValue != It.value()) {
          Changed.append(It.key());
          Changes.append(QString("%1: %2 -> %3")
                             .arg(It.key(), JsonValueText(OldValue),
                                  JsonValueText(It.value())));
        }
      }
      if (ChangedFields)
        *ChangedFields = Changed;
      return Changes.isEmpty() ? "No field changes" : Changes.join(" | ");
    }

    QString JsonValueText(const QJsonValue &Value) {
      if (Value.isUndefined())
        return "(missing)";
      if (Value.isNull())
        return "null";
      if (Value.isBool())
        return Value.toBool() ? "true" : "false";
      if (Value.isDouble())
        return QString::number(Value.toDouble());
      if (Value.isString())
        return Value.toString();
      return QString::fromUtf8(QJsonDocument(Value.toObject()).toJson(
                                   QJsonDocument::Compact))
          .trimmed();
    }

    bool ParsePointerString(const QJsonObject &Object, const char *Key,
                                   quint64 &Value, QString &Error) {
      Value = 0;
      const QJsonValue Json = Object.value(QLatin1String(Key));
      if (!Json.isString()) {
        Error = QString("Field `%1` must be a string pointer.").arg(Key);
        return false;
      }
      bool Ok = false;
      Value = Json.toString().trimmed().toULongLong(&Ok, 0);
      if (!Ok) {
        Error = QString("Field `%1` has invalid pointer text.").arg(Key);
        return false;
      }
      return true;
    }

    bool ParseProcess(const QJsonObject &Object, ProcessSnapshotEntry &Out,
                             QString &Error) {
      if (!Object.contains("Pid") || !Object.value("Pid").isDouble()) {
        Error = "Process entry missing numeric `Pid`.";
        return false;
      }
      Out.Pid = static_cast<quint32>(Object.value("Pid").toInt());
      Out.ParentPid = static_cast<quint32>(Object.value("ParentPid").toInt());
      Out.ImageName = Object.value("ImageName").toString();
      Out.ImagePath = Object.value("ImagePath").toString();
      if (!ParsePointerString(Object, "Eprocess", Out.Eprocess, Error))
        return false;
      Out.Ppl = Object.value("Ppl").toBool(false);
      Out.SessionId = static_cast<quint32>(Object.value("SessionId").toInt());
      Out.ThreadCount = static_cast<quint32>(Object.value("ThreadCount").toInt());
      Out.HandleCount = static_cast<quint32>(Object.value("HandleCount").toInt());
      Out.CreateTime = Object.value("CreateTime").toString();
      return true;
    }

    bool ParseDriver(const QJsonObject &Object, DriverSnapshotEntry &Out,
                            QString &Error) {
      Out.ServiceName = Object.value("ServiceName").toString();
      Out.DisplayName = Object.value("DisplayName").toString();
      Out.ImagePath = Object.value("ImagePath").toString();
      if (!ParsePointerString(Object, "Base", Out.Base, Error))
        return false;
      Out.Size = static_cast<quint32>(Object.value("Size").toInt());
      Out.StartType = static_cast<quint32>(Object.value("StartType").toInt());
      Out.State = static_cast<quint32>(Object.value("State").toInt());
      if (!ParsePointerString(Object, "DriverObject", Out.DriverObject, Error))
        return false;
      return true;
    }

    bool ParseCallback(const QJsonObject &Object,
                              CallbackSnapshotEntry &Out, QString &Error) {
      Out.Type = Object.value("Type").toString();
      Out.Flags = static_cast<quint32>(Object.value("Flags").toInt());
      if (!ParsePointerString(Object, "Address", Out.Address, Error))
        return false;
      Out.ModuleName = Object.value("ModuleName").toString();
      Out.SourceName = Object.value("SourceName").toString();
      return true;
    }

    bool ParseDocument(const QByteArray &Bytes, SnapshotDocument &Out,
                              QString &Error) {
      QJsonParseError ParseError{};
      const QJsonDocument Document = QJsonDocument::fromJson(Bytes, &ParseError);
      if (ParseError.error != QJsonParseError::NoError || !Document.isObject()) {
        Error = QString("Invalid JSON: %1").arg(ParseError.errorString());
        return false;
      }
      const QJsonObject Root = Document.object();
      const QJsonObject Meta = Root.value("Meta").toObject();
      if (Meta.isEmpty()) {
        Error = "Snapshot JSON missing `Meta` object.";
        return false;
      }
      const int Version = Meta.value("SchemaVersion").toInt(-1);
      if (Version != 1 && Version != 2) {
        Error = QString("Unsupported schema version %1. Expected 1 or %2.")
                    .arg(Version)
                    .arg(2);
        return false;
      }
      SnapshotDocument Parsed;
      Parsed.Source = "json";
      Parsed.Meta.SchemaVersion = Version;
      Parsed.Meta.CapturedAtUtc = Meta.value("CapturedAtUtc").toString();
      Parsed.Meta.MachineName = Meta.value("MachineName").toString();
      Parsed.Meta.WindowsVersion = Meta.value("WindowsVersion").toString();
      Parsed.Meta.AppVersion = Meta.value("AppVersion").toString();
      const QJsonObject DriverState = Meta.value("DriverState").toObject();
      Parsed.Meta.DriverState.AegisCoreAvailable =
          DriverState.value("AegisCoreAvailable").toBool(false);
      Parsed.Meta.DriverState.AegisSentinelAvailable =
          DriverState.value("AegisSentinelAvailable").toBool(false);
      const auto ParseArray = [&Error](const QJsonObject &RootObject,
                                       const char *Name, auto Parser,
                                       auto &Output) {
        const QJsonValue Value = RootObject.value(QLatin1String(Name));
        if (!Value.isArray()) {
          Error = QString("Snapshot JSON missing `%1` array.").arg(Name);
          return false;
        }
        for (const QJsonValue &Item : Value.toArray()) {
          if (!Item.isObject()) {
            Error = QString("Array `%1` contains a non-object item.").arg(Name);
            return false;
          }
          typename std::decay_t<decltype(Output)>::value_type Entry;
          if (!Parser(Item.toObject(), Entry, Error))
            return false;
          Output.push_back(std::move(Entry));
        }
        return true;
      };
      if (!ParseArray(Root, "Processes", ParseProcess, Parsed.Processes) ||
          !ParseArray(Root, "Drivers", ParseDriver, Parsed.Drivers) ||
          !ParseArray(Root, "Callbacks", ParseCallback, Parsed.Callbacks)) {
        return false;
      }
      if (Version == 2) {
        if (!Root.value("Collections").isObject()) { Error = "Snapshot is missing the Collections object"; return false; }
        Parsed.Collections = Root.value("Collections").toObject();
        for (auto I = Parsed.Collections.begin(); I != Parsed.Collections.end(); ++I)
          if (!I.value().isObject() || !I.value().toObject().value("records").isArray()) { Error = "Invalid snapshot collection"; return false; }
      }
      Out = std::move(Parsed);
      return true;
    }

    QJsonObject DocumentJson(const SnapshotDocument &Document) {
      QJsonObject Root;
      Root.insert("Meta", ToJson(Document.Meta));
      QJsonArray Processes;
      for (const ProcessSnapshotEntry &Entry : Document.Processes)
        Processes.append(ToJson(Entry));
      QJsonArray Drivers;
      for (const DriverSnapshotEntry &Entry : Document.Drivers)
        Drivers.append(ToJson(Entry));
      QJsonArray Callbacks;
      for (const CallbackSnapshotEntry &Entry : Document.Callbacks)
        Callbacks.append(ToJson(Entry));
      Root.insert("Processes", Processes);
      Root.insert("Drivers", Drivers);
      Root.insert("Callbacks", Callbacks);
      if (Document.Meta.SchemaVersion >= 2) Root.insert("Collections", Document.Collections);
      return Root;
    }

    QByteArray SerializeDocument(const SnapshotDocument &Document) {
      return QJsonDocument(DocumentJson(Document)).toJson(QJsonDocument::Indented);
    }

    void AddUniqueDiffEntry(QHash<QString, QJsonObject> &Map,
                                   QHash<QString, QString> &Names,
                                   const QString &Group, const QString &Key,
                                   const QJsonObject &Object,
                                   const QString &Name,
                                   QStringList &Warnings) {
      if (Map.contains(Key)) {
        Warnings.append(QString("%1 duplicate key `%2` detected; kept first entry.")
                            .arg(Group, Key));
        return;
      }
      Map.insert(Key, Object);
      Names.insert(Key, Name);
    }

    std::vector<DiffRow>
    BuildProcessDiffRows(const std::vector<ProcessSnapshotEntry> &OldEntries,
                         const std::vector<ProcessSnapshotEntry> &NewEntries,
                         DiffStats &Stats, QStringList &Warnings) {
      std::vector<DiffRow> Rows;
      QHash<QString, QJsonObject> OldMap;
      QHash<QString, QString> OldNames;
      QHash<QString, QJsonObject> NewMap;
      QHash<QString, QString> NewNames;
      for (const ProcessSnapshotEntry &Entry : OldEntries)
        AddUniqueDiffEntry(OldMap, OldNames, "Processes", ProcessKey(Entry),
                           ToJson(Entry),
                           Entry.ImageName.isEmpty() ? QString::number(Entry.Pid)
                                                     : Entry.ImageName,
                           Warnings);
      for (const ProcessSnapshotEntry &Entry : NewEntries)
        AddUniqueDiffEntry(NewMap, NewNames, "Processes", ProcessKey(Entry),
                           ToJson(Entry),
                           Entry.ImageName.isEmpty() ? QString::number(Entry.Pid)
                                                     : Entry.ImageName,
                           Warnings);
      for (auto It = NewMap.cbegin(); It != NewMap.cend(); ++It) {
        if (!OldMap.contains(It.key())) {
          DiffRow Row;
          Row.Category = "Processes";
          Row.State = "Added";
          Row.Key = It.key();
          Row.PrimaryName = NewNames.value(It.key());
          Row.Summary = "Present only in snapshot B";
          Row.NewValue = It.value();
          Rows.push_back(std::move(Row));
          Stats.Added++;
        }
      }
      for (auto It = OldMap.cbegin(); It != OldMap.cend(); ++It) {
        if (!NewMap.contains(It.key())) {
          DiffRow Row;
          Row.Category = "Processes";
          Row.State = "Removed";
          Row.Key = It.key();
          Row.PrimaryName = OldNames.value(It.key());
          Row.Summary = "Present only in snapshot A";
          Row.OldValue = It.value();
          Rows.push_back(std::move(Row));
          Stats.Removed++;
        }
      }
      for (auto It = NewMap.cbegin(); It != NewMap.cend(); ++It) {
        if (!OldMap.contains(It.key()))
          continue;
        const QJsonObject OldObject = OldMap.value(It.key());
        const QJsonObject NewObject = It.value();
        if (OldObject == NewObject)
          continue;
        DiffRow Row;
        Row.Category = "Processes";
        Row.State = "Modified";
        Row.Key = It.key();
        Row.PrimaryName = NewNames.value(It.key());
        Row.Summary = ProcessSummary(OldObject, NewObject, &Row.ChangedFields);
        Row.OldValue = OldObject;
        Row.NewValue = NewObject;
        Rows.push_back(std::move(Row));
        Stats.Modified++;
      }
      Stats.Warnings = Warnings.size();
      std::stable_sort(Rows.begin(), Rows.end(),
                       [](const DiffRow &Left, const DiffRow &Right) {
                         if (Left.State != Right.State)
                           return Left.State < Right.State;
                         return Left.Key < Right.Key;
                       });
      return Rows;
    }

    std::vector<DiffRow>
    BuildDriverDiffRows(const std::vector<DriverSnapshotEntry> &OldEntries,
                        const std::vector<DriverSnapshotEntry> &NewEntries,
                        DiffStats &Stats, QStringList &Warnings) {
      std::vector<DiffRow> Rows;
      QHash<QString, QJsonObject> OldMap;
      QHash<QString, QString> OldNames;
      QHash<QString, QJsonObject> NewMap;
      QHash<QString, QString> NewNames;
      for (const DriverSnapshotEntry &Entry : OldEntries)
        AddUniqueDiffEntry(OldMap, OldNames, "Drivers", DriverKey(Entry),
                           ToJson(Entry),
                           Entry.ServiceName.isEmpty() ? Entry.ImagePath
                                                       : Entry.ServiceName,
                           Warnings);
      for (const DriverSnapshotEntry &Entry : NewEntries)
        AddUniqueDiffEntry(NewMap, NewNames, "Drivers", DriverKey(Entry),
                           ToJson(Entry),
                           Entry.ServiceName.isEmpty() ? Entry.ImagePath
                                                       : Entry.ServiceName,
                           Warnings);
      for (auto It = NewMap.cbegin(); It != NewMap.cend(); ++It) {
        if (!OldMap.contains(It.key())) {
          DiffRow Row;
          Row.Category = "Drivers";
          Row.State = "Added";
          Row.Key = It.key();
          Row.PrimaryName = NewNames.value(It.key());
          Row.Summary = "Present only in snapshot B";
          Row.NewValue = It.value();
          Rows.push_back(std::move(Row));
          Stats.Added++;
        }
      }
      for (auto It = OldMap.cbegin(); It != OldMap.cend(); ++It) {
        if (!NewMap.contains(It.key())) {
          DiffRow Row;
          Row.Category = "Drivers";
          Row.State = "Removed";
          Row.Key = It.key();
          Row.PrimaryName = OldNames.value(It.key());
          Row.Summary = "Present only in snapshot A";
          Row.OldValue = It.value();
          Rows.push_back(std::move(Row));
          Stats.Removed++;
        }
      }
      for (auto It = NewMap.cbegin(); It != NewMap.cend(); ++It) {
        if (!OldMap.contains(It.key()))
          continue;
        const QJsonObject OldObject = OldMap.value(It.key());
        const QJsonObject NewObject = It.value();
        if (OldObject == NewObject)
          continue;
        DiffRow Row;
        Row.Category = "Drivers";
        Row.State = "Modified";
        Row.Key = It.key();
        Row.PrimaryName = NewNames.value(It.key());
        Row.Summary = DriverSummary(OldObject, NewObject, &Row.ChangedFields);
        Row.OldValue = OldObject;
        Row.NewValue = NewObject;
        Rows.push_back(std::move(Row));
        Stats.Modified++;
      }
      Stats.Warnings = Warnings.size();
      std::stable_sort(Rows.begin(), Rows.end(),
                       [](const DiffRow &Left, const DiffRow &Right) {
                         if (Left.State != Right.State)
                           return Left.State < Right.State;
                         return Left.Key < Right.Key;
                       });
      return Rows;
    }

    std::vector<DiffRow>
    BuildCallbackDiffRows(const std::vector<CallbackSnapshotEntry> &OldEntries,
                          const std::vector<CallbackSnapshotEntry> &NewEntries,
                          DiffStats &Stats, QStringList &Warnings) {
      std::vector<DiffRow> Rows;
      QHash<QString, QJsonObject> OldMap;
      QHash<QString, QString> OldNames;
      QHash<QString, QJsonObject> NewMap;
      QHash<QString, QString> NewNames;
      for (const CallbackSnapshotEntry &Entry : OldEntries)
        AddUniqueDiffEntry(OldMap, OldNames, "Callbacks", CallbackKey(Entry),
                           ToJson(Entry),
                           Entry.ModuleName.isEmpty() ? Entry.Type
                                                      : Entry.ModuleName,
                           Warnings);
      for (const CallbackSnapshotEntry &Entry : NewEntries)
        AddUniqueDiffEntry(NewMap, NewNames, "Callbacks", CallbackKey(Entry),
                           ToJson(Entry),
                           Entry.ModuleName.isEmpty() ? Entry.Type
                                                      : Entry.ModuleName,
                           Warnings);
      for (auto It = NewMap.cbegin(); It != NewMap.cend(); ++It) {
        if (!OldMap.contains(It.key())) {
          DiffRow Row;
          Row.Category = "Callbacks";
          Row.State = "Added";
          Row.Key = It.key();
          Row.PrimaryName = NewNames.value(It.key());
          Row.Summary = "Present only in snapshot B";
          Row.NewValue = It.value();
          Rows.push_back(std::move(Row));
          Stats.Added++;
        }
      }
      for (auto It = OldMap.cbegin(); It != OldMap.cend(); ++It) {
        if (!NewMap.contains(It.key())) {
          DiffRow Row;
          Row.Category = "Callbacks";
          Row.State = "Removed";
          Row.Key = It.key();
          Row.PrimaryName = OldNames.value(It.key());
          Row.Summary = "Present only in snapshot A";
          Row.OldValue = It.value();
          Rows.push_back(std::move(Row));
          Stats.Removed++;
        }
      }
      for (auto It = NewMap.cbegin(); It != NewMap.cend(); ++It) {
        if (!OldMap.contains(It.key()))
          continue;
        const QJsonObject OldObject = OldMap.value(It.key());
        const QJsonObject NewObject = It.value();
        if (OldObject == NewObject)
          continue;
        DiffRow Row;
        Row.Category = "Callbacks";
        Row.State = "Modified";
        Row.Key = It.key();
        Row.PrimaryName = NewNames.value(It.key());
        Row.Summary = CallbackSummary(OldObject, NewObject, &Row.ChangedFields);
        Row.OldValue = OldObject;
        Row.NewValue = NewObject;
        Rows.push_back(std::move(Row));
        Stats.Modified++;
      }
      Stats.Warnings = Warnings.size();
      std::stable_sort(Rows.begin(), Rows.end(),
                       [](const DiffRow &Left, const DiffRow &Right) {
                         if (Left.State != Right.State)
                           return Left.State < Right.State;
                         return Left.Key < Right.Key;
                       });
      return Rows;
    }

    SnapshotDiffResult BuildDiff(const SnapshotDocument &A,
                                        const SnapshotDocument &B) {
      SnapshotDiffResult Result;
      Result.Processes =
          BuildProcessDiffRows(A.Processes, B.Processes, Result.ProcessStats,
                               Result.Warnings);
      Result.Drivers =
          BuildDriverDiffRows(A.Drivers, B.Drivers, Result.DriverStats,
                              Result.Warnings);
      Result.Callbacks =
          BuildCallbackDiffRows(A.Callbacks, B.Callbacks, Result.CallbackStats,
                                Result.Warnings);
      for (auto I = A.Collections.begin(); I != A.Collections.end(); ++I) {
        if (!B.Collections.contains(I.key())) { Result.Warnings.append(I.key() + ": absent from snapshot B"); continue; }
        Result.CollectionDiffs[I.key()] = AegisNT::CompareSystemSnapshots(I.value().toObject(), B.Collections.value(I.key()).toObject());
        if (Result.CollectionDiffs[I.key()].toObject().contains("error")) Result.Warnings.append(I.key() + ": " + Result.CollectionDiffs[I.key()].toObject().value("error").toString());
      }
      for (auto I = B.Collections.begin(); I != B.Collections.end(); ++I)
        if (!A.Collections.contains(I.key())) Result.Warnings.append(I.key() + ": absent from snapshot A (older snapshots do not contain additional collections)");
      for (const auto &P : A.Processes) if (P.CreateTime.isEmpty()) { Result.Warnings.append("Snapshot A contains processes without creation time; PID reuse cannot be resolved for those entries."); break; }
      for (const auto &P : B.Processes) if (P.CreateTime.isEmpty()) { Result.Warnings.append("Snapshot B contains processes without creation time; PID reuse cannot be resolved for those entries."); break; }
      return Result;
    }
} // 命名空间 SnapshotModel

QWidget *CreateSnapshotLabPage() {
  // 模型已提取到 SnapshotModel 命名空间（供控制台前端复用）。
  using namespace SnapshotModel;
  struct SnapshotLabPage final : public AegisNT::PageBase {
    explicit SnapshotLabPage(QWidget *Parent = nullptr) : AegisNT::PageBase(nullptr, Parent) {
      setObjectName("SnapshotLabPage");
      auto *Layout = GetMainLayout();
      ConfigurePageLayout(Layout);

      auto *Toolbar = new QHBoxLayout;
      ConfigureToolbarLayout(Toolbar);
      CaptureButton = MakeButton("Capture", true);
      LoadButton = MakeButton("Load JSON");
      SaveButton = MakeButton("Save JSON");
      CompareButton = MakeButton("Compare A/B");
      ClearButton = MakeButton("Clear");
      BaselineButton = MakeButton("Set Baseline");
      CaptureButton->setObjectName("SnapshotCapture");
      LoadButton->setObjectName("SnapshotLoad");
      SaveButton->setObjectName("SnapshotSave");
      CompareButton->setObjectName("SnapshotCompare");
      ClearButton->setObjectName("SnapshotClear");
      BaselineButton->setObjectName("SnapshotBaseline");
      WatchCombo = new ComboBox;
      WatchCombo->setObjectName("SnapshotWatch");
      WatchCombo->addItems({"Watch off", "Watch 5 min", "Watch 15 min",
                            "Watch 60 min"});
      WatchCombo->setCurrentIndex(0);
      for (PushButton *Button :
           {CaptureButton, LoadButton, SaveButton, CompareButton, ClearButton,
            BaselineButton})
        ConfigureActionButton(Button, 88, KStandardButtonHeight);
      SaveButton->setEnabled(false);
      CompareButton->setEnabled(false);
      ProgressRing = new IndeterminateProgressRing(this, false);
      ProgressRing->setFixedSize(22, 22);
      ProgressRing->hide();
      StatusLabel = new BodyLabel("Ready");
      StatusLabel->setObjectName("SnapshotStatus");
      StatusLabel->setWordWrap(true);
      StatusLabel->setProperty("TextRole", "Muted");
      Toolbar->addWidget(CaptureButton);
      Toolbar->addWidget(LoadButton);
      Toolbar->addWidget(SaveButton);
      Toolbar->addWidget(CompareButton);
      Toolbar->addWidget(ClearButton);
      Toolbar->addStretch(1);
      Toolbar->addWidget(ProgressRing);
      Layout->addLayout(Toolbar);
      auto *WatchToolbar = new QHBoxLayout;
      ConfigureToolbarLayout(WatchToolbar);
      WatchToolbar->addWidget(BaselineButton);
      WatchToolbar->addWidget(WatchCombo);
      WatchToolbar->addStretch(1);
      Layout->addLayout(WatchToolbar);

      BaselineTimer = new QTimer(this);
      QObject::connect(
          BaselineButton, &QPushButton::clicked, this, [this] {
            const QString Path = FluentFileDialog::getOpenFileName(
                this, "Load baseline snapshot", {}, "JSON (*.json)");
            if (Path.isEmpty())
              return;
            QFile File(Path);
            if (!File.open(QIODevice::ReadOnly)) {
              ShowErrorNotice(this, "Snapshot",
                              "Failed to open baseline: " +
                                  File.errorString());
              return;
            }
            SnapshotDocument Document;
            QString Error;
            if (!ParseDocument(File.readAll(), Document, Error)) {
              ShowErrorNotice(this, "Snapshot", Error);
              return;
            }
            Baseline = std::move(Document);
            StatusLabel->setText(
                QString("Baseline loaded (%1 processes, %2 drivers, %3 callbacks)")
                    .arg(Baseline->Processes.size())
                    .arg(Baseline->Drivers.size())
                    .arg(Baseline->Callbacks.size()));
          });
      QObject::connect(
          WatchCombo, &ComboBox::currentIndexChanged, this, [this](int Index) {
            if (Index <= 0) {
              BaselineTimer->stop();
              return;
            }
            if (!Baseline.has_value()) {
              ShowErrorNotice(this, "Snapshot",
                              "Load a baseline JSON first (Set Baseline).");
              WatchCombo->setCurrentIndex(0);
              return;
            }
            const int Minutes = Index == 1 ? 5 : Index == 2 ? 15 : 60;
            SetConfigurationValue("Snapshot", "WatchIntervalMinutes", Minutes);
            BaselineTimer->start(Minutes * 60 * 1000);
            StatusLabel->setText(
                QString("Baseline watch active (%1 min)").arg(Minutes));
          });
      QObject::connect(BaselineTimer, &QTimer::timeout, this,
                       [this] { RunBaselineCheck(); });

      // Selection and metadata are compact controls above the result area.
      // A slot table and a second navigation table used to consume most of
      // the width even though neither contains tabular result data.
      SlotTabs = new TabBar;
      SlotTabs->setObjectName("SnapshotSlots");
      SlotTabs->setAddButtonVisible(false);
      SlotTabs->setTabsClosable(false);
      SlotTabs->setMovable(false);
      SlotTabs->addTab("snapshot-a", "Snapshot A");
      SlotTabs->addTab("snapshot-b", "Snapshot B");
      Layout->addWidget(SlotTabs);
      SlotDetails = new BodyLabel;
      SlotDetails->setObjectName("SnapshotSlotDetails");
      SlotDetails->setWordWrap(true);
      SlotDetails->setProperty("TextRole", "Muted");
      Layout->addWidget(SlotDetails);

      DiffTabs = new TabBar;
      DiffTabs->setObjectName("SnapshotCategories");
      DiffTabs->setAddButtonVisible(false);
      DiffTabs->setTabsClosable(false);
      DiffTabs->setMovable(false);
      DiffTabs->addTab("processes", "Processes");
      DiffTabs->addTab("drivers", "Drivers");
      DiffTabs->addTab("callbacks", "Callbacks");
      DiffTabs->addTab("summary", "Summary");
      Layout->addWidget(DiffTabs);

      DiffPages = new QStackedWidget;
      DiffPages->setObjectName("SnapshotResults");
      ProcessDiffTable =
          CreateDiffTable({"State", "Key", "Primary Name", "Change Summary"});
      ProcessDiffTable->setObjectName("SnapshotProcessDiff");
      DriverDiffTable =
          CreateDiffTable({"State", "Key", "Primary Name", "Change Summary"});
      DriverDiffTable->setObjectName("SnapshotDriverDiff");
      CallbackDiffTable =
          CreateDiffTable({"State", "Key", "Primary Name", "Change Summary"});
      CallbackDiffTable->setObjectName("SnapshotCallbackDiff");
      for (auto *Table : {ProcessDiffTable, DriverDiffTable, CallbackDiffTable}) {
        Table->setProperty("NlTitle", "Comparison results");
        Table->setProperty("NlEmptyText", "Load or capture both snapshots, then compare A/B.");
      }
      SummaryView = new PlainTextEdit;
      SummaryView->setReadOnly(true);
      SummaryView->setPlaceholderText("Compare A and B to view summary.");
      SummaryView->setFont(QFont("Cascadia Mono", 10));
      InstallFluentScrollBar(SummaryView, Qt::Vertical);
      DiffPages->addWidget(ProcessDiffTable);
      DiffPages->addWidget(DriverDiffTable);
      DiffPages->addWidget(CallbackDiffTable);
      DiffPages->addWidget(SummaryView);
      Layout->addWidget(DiffPages, 1);
      Layout->addWidget(StatusLabel);

      QObject::connect(CaptureButton, &QPushButton::clicked, this,
                       [this] { CaptureIntoNextSlot(); });
      QObject::connect(LoadButton, &QPushButton::clicked, this,
                       [this] { LoadSnapshotFromJson(); });
      QObject::connect(SaveButton, &QPushButton::clicked, this,
                       [this] { SaveSelectedSnapshot(); });
      QObject::connect(CompareButton, &QPushButton::clicked, this,
                       [this] { CompareSnapshots(); });
      QObject::connect(ClearButton, &QPushButton::clicked, this,
                       [this] { ClearAll(); });
      QObject::connect(
          SlotTabs, &TabBar::currentChanged, this,
          [this](int) { RefreshUiState(); });
      QObject::connect(DiffTabs, &TabBar::currentChanged, DiffPages,
                       [this](int Row) {
                         if (Row >= 0 && Row < DiffPages->count())
                           DiffPages->setCurrentIndex(Row);
                       });
      ConnectDiffDoubleClick(ProcessDiffTable, DiffCategory::Process);
      ConnectDiffDoubleClick(DriverDiffTable, DiffCategory::Driver);
      ConnectDiffDoubleClick(CallbackDiffTable, DiffCategory::Callback);

      SlotTabs->setCurrentIndex(0);
      DiffTabs->setCurrentIndex(0);
      RefreshUiState();
    }

  private:
    TableWidget *CreateDiffTable(const QStringList &Headers) {
      auto *Table = MakeTable(Headers);
      Table->setSelectionMode(QAbstractItemView::SingleSelection);
      Table->setSelectionBehavior(QAbstractItemView::SelectRows);
      Table->setSortingEnabled(true);
      Table->horizontalHeader()->setSectionResizeMode(
          0, QHeaderView::ResizeToContents);
      Table->horizontalHeader()->setSectionResizeMode(
          1, QHeaderView::ResizeToContents);
      Table->horizontalHeader()->setSectionResizeMode(
          2, QHeaderView::ResizeToContents);
      Table->horizontalHeader()->setSectionResizeMode(3, QHeaderView::Stretch);
      return Table;
    }

    void ConnectDiffDoubleClick(TableWidget *Table, DiffCategory Category) {
      QObject::connect(
          Table, &QTableWidget::cellDoubleClicked, this,
          [this, Table, Category](int Row, int) {
            if (Row < 0 || Row >= Table->rowCount())
              return;
            const QTableWidgetItem *Item = Table->item(Row, 0);
            if (!Item)
              return;
            const int Index = Item->data(Qt::UserRole).toInt();
            const std::vector<DiffRow> *Rows = nullptr;
            switch (Category) {
            case DiffCategory::Process:
              Rows = &LastDiff.Processes;
              break;
            case DiffCategory::Driver:
              Rows = &LastDiff.Drivers;
              break;
            case DiffCategory::Callback:
              Rows = &LastDiff.Callbacks;
              break;
            }
            if (!Rows)
              return;
            if (Index < 0 || Index >= static_cast<int>(Rows->size()))
              return;
            ShowDiffDetails((*Rows)[static_cast<size_t>(Index)]);
          });
    }

    void ShowDiffDetails(const DiffRow &Row) {
      auto *Dialog = new QDialog(this);
      Dialog->setAttribute(Qt::WA_DeleteOnClose);
      Dialog->setWindowTitle(Row.Category + " Diff Details");
      Dialog->resize(1020, 670);
      auto *Layout = new QVBoxLayout(Dialog);
      auto *Summary = new BodyLabel(
          QString("%1 | %2 | %3").arg(Row.State, Row.Key, Row.PrimaryName));
      Layout->addWidget(Summary);
      auto *Fields = new BodyLabel("Changed fields: " +
                                   (Row.ChangedFields.isEmpty()
                                        ? QString("(none)")
                                        : Row.ChangedFields.join(", ")));
      Fields->setWordWrap(true);
      Layout->addWidget(Fields);
      auto *DiffSplitter = new Splitter(Qt::Horizontal);
      auto *OldText = new PlainTextEdit;
      auto *NewText = new PlainTextEdit;
      OldText->setReadOnly(true);
      NewText->setReadOnly(true);
      OldText->setFont(QFont("Cascadia Mono", 10));
      NewText->setFont(QFont("Cascadia Mono", 10));
      OldText->setPlainText(
          QString::fromUtf8(QJsonDocument(Row.OldValue).toJson(
                                QJsonDocument::Indented))
              .trimmed());
      NewText->setPlainText(
          QString::fromUtf8(QJsonDocument(Row.NewValue).toJson(
                                QJsonDocument::Indented))
              .trimmed());
      DiffSplitter->addWidget(OldText);
      DiffSplitter->addWidget(NewText);
      Layout->addWidget(DiffSplitter, 1);
      auto *Close = MakeButton("Close", true);
      Layout->addWidget(Close, 0, Qt::AlignRight);
      QObject::connect(Close, &QPushButton::clicked, Dialog, &QDialog::accept);
      ApplyDialogTheme(Dialog);
      Dialog->show();
    }

    void UpdateSlotRow(int Row, const std::optional<SnapshotDocument> &Document) {
      QString Summary;
      if (!Document.has_value()) {
        Summary = TranslateText("Empty") + " · " +
                  TranslateText("Load or capture a snapshot to get started.");
      } else {
        const SnapshotDocument &Value = *Document;
        Summary = QString("%1 · %2 · %3 %4 · %5 %6 · %7 %8")
            .arg(Value.Source, Value.Meta.CapturedAtUtc)
            .arg(Value.Processes.size()).arg(TranslateText("Processes"))
            .arg(Value.Drivers.size()).arg(TranslateText("Drivers"))
            .arg(Value.Callbacks.size()).arg(TranslateText("Callbacks"));
      }
      if (auto *Tab = SlotTabs->tabItem(Row))
        Tab->setToolTip(Summary);
      if (SlotTabs->currentIndex() == Row)
        SlotDetails->setText(Summary);
    }

    void RefreshUiState() {
      UpdateSlotRow(0, SnapshotA);
      UpdateSlotRow(1, SnapshotB);
      const bool HasA = SnapshotA.has_value();
      const bool HasB = SnapshotB.has_value();
      SaveButton->setEnabled(SelectedSnapshot().has_value());
      CompareButton->setEnabled(HasA && HasB);
      QStringList Parts;
      const auto AppendSnapshotState = [&Parts](const char *Name,
                                                const std::optional<SnapshotDocument> &Doc) {
        if (!Doc.has_value())
          return;
        Parts.append(QString("%1:%2 %3 P:%4 D:%5 C:%6")
                         .arg(Name)
                         .arg(Doc->Source)
                         .arg(Doc->Meta.CapturedAtUtc)
                         .arg(Doc->Processes.size())
                         .arg(Doc->Drivers.size())
                         .arg(Doc->Callbacks.size()));
      };
      AppendSnapshotState("A", SnapshotA);
      AppendSnapshotState("B", SnapshotB);
      if (HasDiff()) {
        Parts.append(QString("Diff Added:%1 Removed:%2 Modified:%3")
                         .arg(LastDiff.ProcessStats.Added +
                              LastDiff.DriverStats.Added +
                              LastDiff.CallbackStats.Added)
                         .arg(LastDiff.ProcessStats.Removed +
                              LastDiff.DriverStats.Removed +
                              LastDiff.CallbackStats.Removed)
                         .arg(LastDiff.ProcessStats.Modified +
                              LastDiff.DriverStats.Modified +
                              LastDiff.CallbackStats.Modified));
      }
      if (!Busy)
        StatusLabel->setText(Parts.isEmpty() ? "Ready" : Parts.join(" | "));
    }

    bool HasDiff() const {
      return !LastDiff.Processes.empty() || !LastDiff.Drivers.empty() ||
             !LastDiff.Callbacks.empty() || !LastDiff.Warnings.isEmpty();
    }

    std::optional<SnapshotDocument> SelectedSnapshot() const {
      const int Row = SlotTabs->currentIndex();
      if (Row == 0)
        return SnapshotA;
      if (Row == 1)
        return SnapshotB;
      return std::nullopt;
    }

    std::optional<SnapshotDocument> *SelectedSnapshotSlot() {
      const int Row = SlotTabs->currentIndex();
      if (Row == 0)
        return &SnapshotA;
      if (Row == 1)
        return &SnapshotB;
      return nullptr;
    }

    std::optional<SlotKind> ChooseOverwriteSlot(const QString &Action) {
      auto *Dialog = new MessageBoxBase(window());
      Dialog->viewLayout()->setContentsMargins(28, 26, 28, 32);
      Dialog->setAttribute(Qt::WA_DeleteOnClose);
      Dialog->setWindowTitle(Action);
      auto *Title = MakeLabel(Action, 16, KTextPrimary, QFont::DemiBold);
      auto *Description = MakeLabel(
          "Snapshot A and B already exist. Choose a slot to overwrite.", 12,
          KTextMuted);
      Description->setWordWrap(true);
      auto *Choice = new ComboBox;
      Choice->addItems({"Overwrite A", "Overwrite B"});
      Choice->setMinimumWidth(360);
      Dialog->viewLayout()->addWidget(Title);
      Dialog->viewLayout()->addWidget(Description);
      Dialog->viewLayout()->addWidget(Choice);
      Dialog->yesButton()->setText("OK");
      Dialog->cancelButton()->setText("Cancel");
      std::optional<SlotKind> Result;
      QObject::connect(Dialog->yesButton(), &QPushButton::clicked, Dialog,
                       [Dialog, Choice, &Result] {
                         Result = Choice->currentIndex() == 1 ? SlotKind::B
                                                              : SlotKind::A;
                         Dialog->accept();
                       });
      QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog,
                       &QDialog::reject);
      Dialog->exec();
      return Result;
    }

    std::optional<SlotKind> DecideTargetSlot(const QString &Action) {
      if (!SnapshotA.has_value())
        return SlotKind::A;
      if (!SnapshotB.has_value())
        return SlotKind::B;
      return ChooseOverwriteSlot(Action);
    }

    void RunBaselineCheck() {
      if (Busy || !Baseline.has_value())
        return;
      SetBusy("Checking baseline...");
      QPointer<SnapshotLabPage> Page(this);
      AegisNT::StartBackgroundWork([Page, Before = *Baseline] {
        CaptureResult Result = CaptureSnapshotDocument();
        QMetaObject::invokeMethod(
            qApp,
            [Page, Before, Result = std::move(Result)]() mutable {
              if (!Page)
                return;
              Page->ClearBusy();
              Page->LastAutoSnapshot = std::move(Result.Document);
              const SnapshotDiffResult Diff =
                  BuildDiff(Before, *Page->LastAutoSnapshot);
              int Changes = static_cast<int>(Diff.Processes.size() +
                                                   Diff.Drivers.size() +
                                                   Diff.Callbacks.size());
              for (auto I = Diff.CollectionDiffs.begin(); I != Diff.CollectionDiffs.end(); ++I) {
                const auto D = I.value().toObject();
                Changes += D.value("added").toArray().size() + D.value("removed").toArray().size() + D.value("modified").toArray().size();
              }
              if (Changes > 0) {
                AegisNotifyTray(QString(
                    "Snapshot baseline drift: %1 change(s) detected.")
                    .arg(Changes));
                ShowWarningNotice(
                    Page, "Snapshot",
                    QString("Baseline drift detected: %1 change(s) "
                            "(processes %2, drivers %3, callbacks %4).")
                        .arg(Changes)
                        .arg(Diff.Processes.size())
                        .arg(Diff.Drivers.size())
                        .arg(Diff.Callbacks.size()));
                Page->StatusLabel->setText(
                    QString("Baseline drift: %1 change(s)").arg(Changes));
              } else {
                Page->StatusLabel->setText(Result.Failures.isEmpty() && Diff.Warnings.isEmpty() ? "Baseline check: no drift" : "Baseline check incomplete; source errors or comparison warnings");
              }
            },
            Qt::QueuedConnection);
      });
    }

    void AssignSnapshot(SlotKind Slot, SnapshotDocument Document) {
      if (Slot == SlotKind::A)
        SnapshotA = std::move(Document);
      else
        SnapshotB = std::move(Document);
      ClearDiffViews();
      RefreshUiState();
    }

    void SetBusy(const QString &Text) {
      Busy = true;
      StatusLabel->setText(Text);
      ProgressRing->show();
      ProgressRing->start();
      CaptureButton->setEnabled(false);
      LoadButton->setEnabled(false);
      SaveButton->setEnabled(false);
      CompareButton->setEnabled(false);
      ClearButton->setEnabled(false);
    }

    void ClearBusy() {
      Busy = false;
      ProgressRing->stop();
      ProgressRing->hide();
      CaptureButton->setEnabled(true);
      LoadButton->setEnabled(true);
      ClearButton->setEnabled(true);
      RefreshUiState();
    }

    void CaptureIntoNextSlot() {
      if (Busy)
        return;
      const std::optional<SlotKind> Slot = DecideTargetSlot("Capture Snapshot");
      if (!Slot.has_value())
        return;
      SetBusy("Capturing snapshot...");
      QPointer<SnapshotLabPage> Page(this);
      AegisNT::StartBackgroundWork([Page, Slot = *Slot] {
        CaptureResult Result = CaptureSnapshotDocument();
        QMetaObject::invokeMethod(
            qApp,
            [Page, Slot, Result = std::move(Result)]() mutable {
              if (!Page)
                return;
              Page->AssignSnapshot(Slot, std::move(Result.Document));
              Page->ClearBusy();
              QString Message =
                  QString("Captured snapshot. Processes:%1 Drivers:%2 Callbacks:%3")
                      .arg(Page->SnapshotFor(Slot)->value().Processes.size())
                      .arg(Page->SnapshotFor(Slot)->value().Drivers.size())
                      .arg(Page->SnapshotFor(Slot)->value().Callbacks.size());
              if (!Result.Failures.isEmpty()) {
                Message += "\nFailures:\n" + Result.Failures.join("\n");
                ShowWarningNotice(Page, "Snapshot", Message);
              } else {
                ShowSuccessNotice(Page, "Snapshot", Message);
              }
            },
            Qt::QueuedConnection);
      });
    }

    std::optional<SnapshotDocument> *SnapshotFor(SlotKind Slot) {
      return Slot == SlotKind::A ? &SnapshotA : &SnapshotB;
    }

    void LoadSnapshotFromJson() {
      if (Busy)
        return;
      const QString Path = FluentFileDialog::getOpenFileName(
          this, "Load Snapshot JSON", QString(),
          "Aegis Snapshot (*.aegis-snapshot.json);;JSON (*.json)");
      if (Path.isEmpty())
        return;
      const std::optional<SlotKind> Slot = DecideTargetSlot("Load Snapshot JSON");
      if (!Slot.has_value())
        return;
      QFile File(Path);
      if (!File.open(QIODevice::ReadOnly)) {
        ShowErrorNotice(this, "Snapshot",
                        "Unable to open file.\n" + QDir::toNativeSeparators(Path));
        return;
      }
      SnapshotDocument Document;
      QString Error;
      if (!ParseDocument(File.readAll(), Document, Error)) {
        ShowErrorNotice(this, "Snapshot", Error);
        return;
      }
      Document.LoadPath = QDir::toNativeSeparators(Path);
      AssignSnapshot(*Slot, std::move(Document));
      ShowSuccessNotice(this, "Snapshot",
                        "Snapshot JSON loaded.\n" +
                            QDir::toNativeSeparators(Path));
    }

    void SaveSelectedSnapshot() {
      const std::optional<SnapshotDocument> Document = SelectedSnapshot();
      if (!Document.has_value()) {
        ShowWarningNotice(this, "Snapshot",
                          "Select Snapshot A or B before saving.");
        return;
      }
      const QString DefaultName =
          QString("snapshot-%1.aegis-snapshot.json")
              .arg(QDateTime::currentDateTimeUtc().toString("yyyyMMdd-hhmmss"));
      const QString Path = FluentFileDialog::getSaveFileName(
          this, "Save Snapshot JSON", DefaultName,
          "Aegis Snapshot (*.aegis-snapshot.json)");
      if (Path.isEmpty())
        return;
      QSaveFile File(Path);
      if (!File.open(QIODevice::WriteOnly)) {
        ShowErrorNotice(this, "Snapshot",
                        "Unable to open file for writing.\n" +
                            QDir::toNativeSeparators(Path));
        return;
      }
      const QByteArray Data = SerializeDocument(*Document);
      if (File.write(Data) != Data.size()) {
        ShowErrorNotice(this, "Snapshot",
                        "Failed to write snapshot JSON.\n" +
                            QDir::toNativeSeparators(Path));
        return;
      }
      if (!File.commit()) {
        ShowErrorNotice(this, "Snapshot",
                        "Failed to save snapshot JSON.\n" +
                            QDir::toNativeSeparators(Path));
        return;
      }
      ShowSuccessNotice(this, "Snapshot",
                        "Snapshot JSON saved.\n" +
                            QDir::toNativeSeparators(Path));
    }

    void CompareSnapshots() {
      if (!SnapshotA.has_value() || !SnapshotB.has_value()) {
        ShowWarningNotice(this, "Snapshot",
                          "Compare requires both Snapshot A and Snapshot B.");
        return;
      }
      LastDiff = BuildDiff(*SnapshotA, *SnapshotB);
      PopulateDiffTable(ProcessDiffTable, LastDiff.Processes);
      PopulateDiffTable(DriverDiffTable, LastDiff.Drivers);
      PopulateDiffTable(CallbackDiffTable, LastDiff.Callbacks);
      SummaryView->setPlainText(BuildSummaryText());
      RefreshUiState();
      if (!LastDiff.Warnings.isEmpty()) {
        ShowWarningNotice(this, "Snapshot",
                          "Compare completed with warnings.\n" +
                              LastDiff.Warnings.join("\n"));
      } else {
        ShowSuccessNotice(this, "Snapshot", "Compare completed.");
      }
    }

    void PopulateDiffTable(TableWidget *Table, const std::vector<DiffRow> &Rows) {
      Table->setSortingEnabled(false);
      Table->clearContents();
      Table->setRowCount(0);
      for (int Index = 0; Index < static_cast<int>(Rows.size()); ++Index) {
        const DiffRow &Row = Rows[static_cast<size_t>(Index)];
        const int TableRow = Table->rowCount();
        Table->insertRow(TableRow);
        auto *State = new QTableWidgetItem(Row.State);
        State->setData(Qt::UserRole, Index);
        Table->setItem(TableRow, 0, State);
        Table->setItem(TableRow, 1, new QTableWidgetItem(Row.Key));
        Table->setItem(TableRow, 2, new QTableWidgetItem(Row.PrimaryName));
        Table->setItem(TableRow, 3, new QTableWidgetItem(Row.Summary));
        Table->setRowHeight(TableRow, KCompactTableRowHeight);
      }
      Table->setSortingEnabled(true);
    }

    QString BuildSummaryText() const {
      QString Text;
      QTextStream Stream(&Text);
      Stream << "Snapshot A\n";
      Stream << "  Source: "
             << (SnapshotA.has_value() ? SnapshotA->Source : "-") << "\n";
      Stream << "  CapturedAtUtc: "
             << (SnapshotA.has_value() ? SnapshotA->Meta.CapturedAtUtc : "-")
             << "\n";
      Stream << "Snapshot B\n";
      Stream << "  Source: "
             << (SnapshotB.has_value() ? SnapshotB->Source : "-") << "\n";
      Stream << "  CapturedAtUtc: "
             << (SnapshotB.has_value() ? SnapshotB->Meta.CapturedAtUtc : "-")
             << "\n\n";
      const auto AppendStats = [&Stream](const char *Name, const DiffStats &Stats,
                                         int TotalRows) {
        Stream << Name << "\n";
        Stream << "  Added: " << Stats.Added << "\n";
        Stream << "  Removed: " << Stats.Removed << "\n";
        Stream << "  Modified: " << Stats.Modified << "\n";
        Stream << "  Total diff rows: " << TotalRows << "\n";
      };
      AppendStats("Processes", LastDiff.ProcessStats,
                  static_cast<int>(LastDiff.Processes.size()));
      AppendStats("Drivers", LastDiff.DriverStats,
                  static_cast<int>(LastDiff.Drivers.size()));
      AppendStats("Callbacks", LastDiff.CallbackStats,
                  static_cast<int>(LastDiff.Callbacks.size()));
      Stream << "\nAdditional collection differences\n" << QString::fromUtf8(QJsonDocument(LastDiff.CollectionDiffs).toJson(QJsonDocument::Indented));
      if (!LastDiff.Warnings.isEmpty()) {
        Stream << "\nWarnings\n";
        for (const QString &Warning : LastDiff.Warnings)
          Stream << "  - " << Warning << "\n";
      }
      return Text.trimmed();
    }

    void ClearDiffViews() {
      LastDiff = SnapshotDiffResult{};
      ProcessDiffTable->clearContents();
      ProcessDiffTable->setRowCount(0);
      DriverDiffTable->clearContents();
      DriverDiffTable->setRowCount(0);
      CallbackDiffTable->clearContents();
      CallbackDiffTable->setRowCount(0);
      SummaryView->clear();
    }

    void ClearAll() {
      if (Busy)
        return;
      SnapshotA.reset();
      SnapshotB.reset();
      ClearDiffViews();
      RefreshUiState();
      ShowSuccessNotice(this, "Snapshot",
                        "Snapshot A, Snapshot B, and diff results cleared.");
    }

    PushButton *CaptureButton = nullptr;
    PushButton *BaselineButton = nullptr;
    ComboBox *WatchCombo = nullptr;
    QTimer *BaselineTimer = nullptr;
    std::optional<SnapshotDocument> Baseline;
    std::optional<SnapshotDocument> LastAutoSnapshot;
    PushButton *LoadButton = nullptr;
    PushButton *SaveButton = nullptr;
    PushButton *CompareButton = nullptr;
    PushButton *ClearButton = nullptr;
    IndeterminateProgressRing *ProgressRing = nullptr;
    BodyLabel *StatusLabel = nullptr;
    TabBar *SlotTabs = nullptr;
    BodyLabel *SlotDetails = nullptr;
    TabBar *DiffTabs = nullptr;
    QStackedWidget *DiffPages = nullptr;
    TableWidget *ProcessDiffTable = nullptr;
    TableWidget *DriverDiffTable = nullptr;
    TableWidget *CallbackDiffTable = nullptr;
    PlainTextEdit *SummaryView = nullptr;
    bool Busy = false;
    std::optional<SnapshotDocument> SnapshotA;
    std::optional<SnapshotDocument> SnapshotB;
    SnapshotDiffResult LastDiff;
  };

  return new SnapshotLabPage;
}
