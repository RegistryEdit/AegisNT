// ============================================================
// 模块运行时（.inc，并入 ZZKEEP0003200000ZZ.cpp）
// ------------------------------------------------------------
// 管理两类"模块"的生命周期：
//  - DLL 模块：实现了 ZZKEEP0003210000ZZ/ZZKEEP0003210001ZZ 导出、派生于
//    ZZKEEP0003220000ZZ 的插件（见 Module/ZZKEEP0003220001ZZ.h），运行时以子线程
//    执行 Run()，ZZKEEP0003230000ZZ 由 Module::ZZKEEP0003230001ZZ 捕获。
//  - 驱动模块：以服务方式加载/卸载 .sys 文件（LoadDriverService）。
// 扫描结果缓存到 DllModules / DriverModules 全局向量。
// ============================================================
bool OptionNameMatches(const std::string &Name, const QStringList &Aliases) {
  const QString CurrentName = QString::fromStdString(Name);
  for (const QString &Alias : Aliases) {
    if (CurrentName.compare(Alias, Qt::CaseInsensitive) == 0)
      return true;
  }
  return false;
}

QString CachedModuleOptionValue(const ModuleEntry &Module,
                                const QStringList &Aliases) {
  for (const ModuleOption &Option : Module.Options) {
    if (OptionNameMatches(Option.Name, Aliases))
      return QString::fromStdString(Option.Value);
  }
  return {};
}

void SetCachedModuleOptionValue(ModuleEntry &Module, const QStringList &Aliases,
                                const QString &Value) {
  for (ModuleOption &Option : Module.Options) {
    if (OptionNameMatches(Option.Name, Aliases))
      Option.Value = Utf8Bytes(Value);
  }
  if (Module.ModuleInstance) {
    auto *Instance = static_cast<ModuleBase *>(Module.ModuleInstance);
    for (const auto &[Name, OptionPointer] : Instance->GetOptions()) {
      Q_UNUSED(OptionPointer);
      if (OptionNameMatches(Name, Aliases))
        Instance->SetOption(Name, Utf8Bytes(Value));
    }
  }
}

QString NormalizedServiceName(QString Name) {
  if (Name.isEmpty())
    Name = "Driver";
  for (QChar &Character : Name) {
    if (!Character.isLetterOrNumber() && Character != '_' && Character != '-')
      Character = '_';
  }
  return Name.left(120);
}

void DestroyModuleInstance(ModuleEntry &Module) {
  // 卸载 DLL 模块：先调用导出 DestroyModule 释放模块实例，再卸载库。
  if (!Module.Handle)
    return;
  if (Module.ModuleInstance) {
    const auto Destroy = reinterpret_cast<void (*)(ModuleBase *)>(
        GetProcAddress(Module.Handle, "DestroyModule"));
    if (Destroy)
      Destroy(static_cast<ModuleBase *>(Module.ModuleInstance));
    Module.ModuleInstance = nullptr;
  }
  FreeLibrary(Module.Handle);
  Module.Handle = nullptr;
  Module.Loaded = false;
  AegisNT::Tui::MarkMutated(); // 模块状态变化：另一前端刷新
}

bool LoadModuleInstance(ModuleEntry &Module, QString *Error = nullptr) {
  // 加载 DLL 模块并解析 ZZKEEP0003240000ZZ/ZZKEEP0003240001ZZ 导出，
  // 随后把缓存的选项逐个写入模块实例（SetOption）。
  if (Module.Loaded && Module.Handle && Module.ModuleInstance)
    return true;
  QJsonObject Manifest; QString ManifestError;
  if (!AegisNT::ValidateModuleManifest(QString::fromStdString(Module.Path), Manifest, ManifestError)) {
    if (Error) *Error = ManifestError;
    return false;
  }
  const std::wstring Path = WidePath(QString::fromStdString(Module.Path));
  HMODULE Handle = LoadLibraryW(Path.c_str());
  if (!Handle) {
    if (Error)
      *Error = QString("LoadLibrary failed (%1)").arg(GetLastError());
    return false;
  }
  const auto Create = reinterpret_cast<ModuleBase *(*)()>(
      GetProcAddress(Handle, "CreateModule"));
  const auto Destroy = reinterpret_cast<void (*)(ModuleBase *)>(
      GetProcAddress(Handle, "DestroyModule"));
  if (!Create || !Destroy) {
    FreeLibrary(Handle);
    if (Error)
      *Error = "CreateModule/DestroyModule exports were not found.";
    return false;
  }
  ModuleBase *Instance = Create();
  if (!Instance) {
    FreeLibrary(Handle);
    if (Error)
      *Error = "CreateModule returned null.";
    return false;
  }
  Module.Handle = Handle;
  Module.SupportsCancel = GetProcAddress(Handle, "StopModule") != nullptr;
  Module.ModuleInstance = Instance;
  for (const ModuleOption &Option : Module.Options) {
    if (!Option.Value.empty())
      Instance->SetOption(Option.Name, Option.Value);
  }
  Module.Loaded = true;
  AegisNT::Tui::MarkMutated(); // 模块状态变化：另一前端刷新
  return true;
}

ModuleEntry ProbeModuleFile(const QString &Path, bool KeepLoaded = false) {
  // 探测单个 DLL 模块：读取名称、类型和选项；自动加载时保留
  // 实例，避免扫描后再次执行 DLL 初始化和模块构造。
  ModuleEntry Module;
  Module.Path = Utf8Bytes(QFileInfo(Path).absoluteFilePath());
  Module.Name = Utf8Bytes(QFileInfo(Path).completeBaseName());
  Module.Category = "DLL Module";
  Module.Description = Module.Name;
  Module.Author = "Unknown";
  QString Error;
  if (!LoadModuleInstance(Module, &Error)) {
    Module.Valid = false;
    Module.Description = Utf8Bytes(Error);
    return Module;
  }
  ModuleBase *Instance = static_cast<ModuleBase *>(Module.ModuleInstance);
  const ModuleInfo Info = Instance->Info();
  Module.Name = Info.Name.empty() ? Module.Name : Info.Name;
  Module.Description =
      Info.Description.empty() ? Module.Name : Info.Description;
  Module.Author = Info.Author.empty() ? "Unknown" : Info.Author;
  Module.Category = ModuleTypeToString(Info.Type);
  for (const auto &[Name, OptionPointer] : Instance->GetOptions()) {
    ModuleOption Item;
    Item.Name = Name;
    Item.Type = OptionPointer->TypeName();
    Item.Value = OptionPointer->GetValue();
    Item.Default = OptionPointer->GetDefaultValue();
    Item.Description = OptionPointer->GetDescription();
    Item.Required = OptionPointer->GetRequired() == OptionRequired::Required;
    Module.Options.push_back(Item);
  }
  if (!KeepLoaded)
    DestroyModuleInstance(Module);
  Module.Valid = true;
  return Module;
}

bool SetDriverLoaded(ModuleEntry &Module, bool Loaded,
                     QString *Error = nullptr);
bool QueryDriverLoadedState(ModuleEntry &Module);
void CleanupManagedDriversOnExit();

bool InvokeModuleWithSeh(ModuleBase *Instance, bool *Result,
                         DWORD *ExceptionCode) {
  if (Result)
    *Result = false;
  if (ExceptionCode)
    *ExceptionCode = ERROR_SUCCESS;

  __try {
    if (Result)
      *Result = Instance->Run();
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    if (ExceptionCode)
      *ExceptionCode = GetExceptionCode();
    return false;
  }
}

bool InvokeModuleCheckWithSeh(ModuleBase *Instance, bool *Result,
                              DWORD *ExceptionCode) {
  if (Result)
    *Result = false;
  if (ExceptionCode)
    *ExceptionCode = ERROR_SUCCESS;

  __try {
    if (Result)
      *Result = Instance->Check();
    return true;
  } __except (EXCEPTION_EXECUTE_HANDLER) {
    if (ExceptionCode)
      *ExceptionCode = GetExceptionCode();
    return false;
  }
}

struct RuntimeModuleScanRequest {
  QStringList ModulePaths;
  QStringList DriverPaths;
  bool LoadModules = false;
  bool LoadDrivers = false;
};

struct RuntimeModuleScanResult {
  std::vector<ModuleEntry> Modules;
  std::vector<ModuleEntry> Drivers;
  QString Error;

  ~RuntimeModuleScanResult() {
    // 成功时条目会被移动给 GUI。未发布的条目仍归属本结果，
    // 即使其所有者在启动期间退出也不例外。
    for (auto &Module : Modules)
      DestroyModuleInstance(Module);
  }
};

QPointer<AegisNT::AsyncStartupTask> RuntimeModuleScanTask;

bool RuntimeModulesScanning() {
  return RuntimeModuleScanTask && RuntimeModuleScanTask->IsRunning();
}

RuntimeModuleScanRequest RuntimeModuleScanConfiguration() {
  RuntimeModuleScanRequest Request;
  // 在 GUI 线程上解析路径并复制配置。worker 绝不读取可变的应用
  // 上下文或已发布的模块容器。
  for (const auto &Path : ConfigurationPaths("Modules", "./Modules"))
    Request.ModulePaths.append(ResolveRuntimePath(Path));
  for (const auto &Path : ConfigurationPaths("Drivers", "./Drivers"))
    Request.DriverPaths.append(ResolveRuntimePath(Path));
  Request.LoadModules = ConfigurationValue("Modules", "AutoLoad", true).toBool();
  Request.LoadDrivers = ConfigurationValue("Drivers", "AutoLoad", true).toBool();
  return Request;
}

void CollectRuntimeModules(const RuntimeModuleScanRequest &Request,
                           RuntimeModuleScanResult &Result) {
  for (const QString &Path : Request.ModulePaths) {
    QDir Directory(Path);
    for (const QFileInfo &File :
         Directory.entryInfoList({"*.dll"}, QDir::Files, QDir::Name))
      // 自动加载会保留探测到的实例，而不是重复构造两次。
      Result.Modules.push_back(ProbeModuleFile(File.absoluteFilePath(),
                                               Request.LoadModules));
  }
  for (const QString &Path : Request.DriverPaths) {
    QDir Directory(Path);
    for (const QFileInfo &File :
         Directory.entryInfoList({"*.sys"}, QDir::Files, QDir::Name)) {
      ModuleEntry Module;
      Module.Name = Utf8Bytes(File.completeBaseName());
      Module.Path = Utf8Bytes(File.absoluteFilePath());
      Module.Category = "System Driver";
      Module.Description = Module.Name;
      Module.Author = "Unknown";
      Module.ServiceName =
          Utf8Bytes(NormalizedServiceName(File.completeBaseName()));
      Module.Loaded = QueryDriverLoadedState(Module);
      Result.Drivers.push_back(Module);
    }
  }

  if (Request.LoadDrivers) {
    QStringList Failures;
    for (ModuleEntry &Driver : Result.Drivers) {
      QString Error;
      if (!SetDriverLoaded(Driver, true, &Error))
        Failures.append(QString::fromStdString(Driver.Name) + ": " +
                        (Error.isEmpty() ? QStringLiteral("Driver auto-load failed.") : Error));
    }
    Result.Error = Failures.join('\n');
  }
}

void PublishRuntimeModules(RuntimeModuleScanResult &Result) {
  DllModules = std::move(Result.Modules);
  DriverModules = std::move(Result.Drivers);
  // 防止结果析构时卸载现已由列表持有的句柄。
  Result.Modules.clear();
  Result.Drivers.clear();
  ModulesScanned = true;
  AegisNT::Tui::MarkMutated();
  if (!Result.Error.isEmpty())
    AppendConsoleOutput("[!] Module scan: " + Result.Error + "\n");
}

void ScanRuntimeModules() {
  // 同步入口仍保留给独立控制台使用。启动期间的 GUI 请求必须遵循
  // 进行中的扫描，而不是与它竞争。
  if (ApplicationState.RuntimeShutdownStarted.load() || ModuleRunning.load() || RuntimeModulesScanning())
    return;
  for (ModuleEntry &Module : DllModules)
    DestroyModuleInstance(Module);
  DllModules.clear();
  DriverModules.clear();
  RuntimeModuleScanResult Result;
  CollectRuntimeModules(RuntimeModuleScanConfiguration(), Result);
  PublishRuntimeModules(Result);
}

void RequestRuntimeModuleScan(QObject *Context,
                              std::function<void()> OnReady = {},
                              bool Rescan = false) {
  if (ApplicationState.RuntimeShutdownStarted.load())
    return;
  if (ModulesScanned && !Rescan && !RuntimeModulesScanning()) {
    if (OnReady)
      OnReady();
    return;
  }
  if (ModuleRunning.load())
    return;
  if (!RuntimeModuleScanTask)
    RuntimeModuleScanTask = new AegisNT::AsyncStartupTask(qApp);
  if (!RuntimeModulesScanning()) {
    // 在开始重新扫描之前先清理旧实例。worker 不会修改任何已发布的
    // 条目；页面在完成前看到的是空列表或加载中列表。
    for (ModuleEntry &Module : DllModules)
      DestroyModuleInstance(Module);
    DllModules.clear();
    DriverModules.clear();
    ModulesScanned = false;
    const auto Request = RuntimeModuleScanConfiguration();
    const auto Result = std::make_shared<RuntimeModuleScanResult>();
    RuntimeModuleScanTask->Start([Request, Result] {
      try {
        CollectRuntimeModules(Request, *Result);
      } catch (const std::exception &Error) {
        Result->Error = QString::fromLocal8Bit(Error.what());
      } catch (...) {
        Result->Error = "Module initialization failed.";
      }
    }, [Result] { PublishRuntimeModules(*Result); });
  }
  if (OnReady)
    RuntimeModuleScanTask->OnFinished(Context, std::move(OnReady));
}

void EnsureRuntimeModulesScanned() {
  if (!ModulesScanned && !RuntimeModulesScanning()) {
    if (qApp && !AegisNT::Tui::ConsoleSurfaceActive())
      RequestRuntimeModuleScan(qApp);
    else
      ScanRuntimeModules();
  }
}

void RequestRuntimeStartup(QObject *Context) {
  // Both renderers enter here after their startup login/Skip flow. The shared
  // scan task belongs to qApp, so switching windows cannot cancel or duplicate
  // DLL/driver initialization that is already in progress.
  if (!Context || ApplicationState.RuntimeShutdownStarted.load() || ModulesScanned)
    return;
  if (ConfigurationValue("Modules", "AutoLoad", true).toBool() ||
      ConfigurationValue("Drivers", "AutoLoad", true).toBool())
    RequestRuntimeModuleScan(Context);
}

void CleanupManagedDriversOnExit() {
  // 程序退出清理：按逆序卸载本次运行期间加载的驱动服务，
  // 失败项汇总后输出到控制台（由入口的退出 guard 触发）。
  if (RuntimeModuleScanTask)
    RuntimeModuleScanTask->Wait();
  if (AegisNT::ApplicationContext().DriverShutdownPerformed.exchange(true))
    return;

  if (!ModulesScanned && DriverModules.empty())
    return;

  QStringList Failures;
  for (auto It = DriverModules.rbegin(); It != DriverModules.rend(); ++It) {
    ModuleEntry &Driver = *It;
    if (!Driver.Loaded)
      continue;
    Driver.Loaded = QueryDriverLoadedState(Driver);
    if (!Driver.Loaded)
      continue;

    QString Error;
    if (!SetDriverLoaded(Driver, false, &Error)) {
      const QString Name = QString::fromStdString(
          Driver.ServiceName.empty() ? Driver.Name : Driver.ServiceName);
      Failures.append(
          Name + ": " +
          (Error.isEmpty() ? "Failed to unload the driver service." : Error));
    }
  }

  if (!Failures.isEmpty()) {
    const std::wstring Message =
        (QStringLiteral("[AegisNT] Driver shutdown cleanup failures:\n") +
         Failures.join('\n'))
            .toStdWString();
    AppendConsoleOutput(QString::fromStdWString(Message) + "\n");
  }
}

void CleanupRuntimeOnExit() {
  if (ApplicationState.RuntimeShutdownStarted.exchange(true))
    return;
  // Interrupt an ZZKEEP0003280000ZZ ZZKEEP0003280001ZZ wait before joining workers or unloading drivers.
  AegisNT::ShutdownDebuggerWorkbench();
  AegisNT::Workbench::ShutdownMemoryWorkbenchService();
  AegisNT::ShutdownKernelDebugService();
  if (ActiveConsoleProcess &&
      ActiveConsoleProcess->state() != QProcess::NotRunning) {
    ActiveConsoleProcess->kill();
    ActiveConsoleProcess->waitForFinished(1000);
  }
  if (RuntimeModuleScanTask)
    RuntimeModuleScanTask->Wait();
  AegisNT::ShutdownOperationTasks();
  AegisNT::Tui::ShutdownTuiTasks();
  AegisNT::ShutdownBackgroundWorkers();
  // 页面析构函数会停止持久监视器；至此所有已注册的 worker 都已
  // 释放其使用的模块与驱动引用。
  ModuleRunning = false;
  RunningModulePath.clear();
  UnprotectProcess(GetCurrentProcessId());
  for (auto It = DllModules.rbegin(); It != DllModules.rend(); ++It)
    DestroyModuleInstance(*It);
  auto &Service = AegisNT::GlobalModuleService();
  for (auto It = Service.GetDllModules().rbegin();
       It != Service.GetDllModules().rend(); ++It)
    Service.DestroyModuleInstance(*It);
  // 子进程可能拥有针对相同驱动服务的记录。先释放本进程的 DLL
  // 依赖，再允许其清理工作停止这些服务。
  AegisNT::Tui::ShutdownConsoleSurface();
  // 两个进程中的插件析构函数均已在驱动清理之前执行完毕。
  CleanupManagedDriversOnExit();
  Service.CleanupOnExit();
}

struct RuntimeShutdownGuard {
  explicit RuntimeShutdownGuard(std::function<void()> Finalize = {})
      : Finalize(std::move(Finalize)) {}
  ~RuntimeShutdownGuard() {
    CleanupRuntimeOnExit();
    if (Finalize)
      Finalize();
  }
  RuntimeShutdownGuard(const RuntimeShutdownGuard &) = delete;
  RuntimeShutdownGuard &operator=(const RuntimeShutdownGuard &) = delete;
private:
  std::function<void()> Finalize;
};

bool SetDriverLoaded(ModuleEntry &Module, bool Loaded, QString *Error) {
  // 以服务方式装载/卸载驱动：装载用驱动的.sys 路径，卸载用服务名；
  // 无论成功与否都回读一次实际状态并写回 Module.Loaded。
  const std::wstring Service =
      QString::fromStdString(Module.ServiceName).toStdWString();
  DWORD Result = 1;
  if (Loaded) {
    const std::wstring Path =
        QString::fromStdString(Module.Path).toStdWString();
    Result = LoadDriverService(Path.c_str(), Service.c_str());
  } else {
    Result = UnloadDriverService(Service.c_str());
  }
  if (Result != 0) {
    Module.Loaded = QueryDriverLoadedState(Module);
    if (Error)
      *Error = Loaded ? "Failed to load the driver service."
                      : "Failed to unload the driver service.";
    return false;
  }
  Module.Loaded = QueryDriverLoadedState(Module);
  AegisNT::Tui::MarkMutated(); // 驱动状态变化：另一前端刷新
  return true;
}

bool QueryDriverLoadedState(ModuleEntry &Module) {
  const std::wstring Service =
      QString::fromStdString(Module.ServiceName).toStdWString();
  if (Service.empty())
    return false;
  return IsDriverServiceRunning(Service.c_str());
}

std::vector<ModuleEntry *> ModulesByCategory(const QString &Category,
                                             bool IncludePayload = false) {
  EnsureRuntimeModulesScanned();
  std::vector<ModuleEntry *> Result;
  for (ModuleEntry &Module : DllModules) {
    if (!Module.Valid)
      continue;
    if (!IncludePayload && Module.Category == "Payload")
      continue;
    if (Category == "All" ||
        QString::fromStdString(Module.Category) == Category)
      Result.push_back(&Module);
  }
  return Result;
}

bool StartModuleExecution(ModuleEntry *Entry, PlainTextEdit *Output) {
  // 启动模块：单实例互斥（ModuleRunning），加载模块、校验必填选项，
  // 在后台线程执行 Run()，并用 SEH/C++ 异常兜底；模块 ZZKEEP0003290000ZZ 经
  // CaptureOutputStreaming 增量解码后追加到模块输出框。
  if (!Entry || ApplicationState.RuntimeShutdownStarted.load() || RuntimeModulesScanning() || ModuleRunning.exchange(true))
    return false;
  QString Error;
  if (!LoadModuleInstance(*Entry, &Error)) {
    ModuleRunning = false;
    AppendModuleOutput("[!] " + Error + "\n");
    return false;
  }
  ModuleBase *Instance = static_cast<ModuleBase *>(Entry->ModuleInstance);
  if (!Instance->ValidateOptions()) {
    ModuleRunning = false;
    AppendModuleOutput("[!] Required options are missing or invalid.\n");
    return false;
  }
  ModuleOutputWidget = Output;
  RunningModulePath = QString::fromStdString(Entry->Path);
  const QString Name = QString::fromStdString(Entry->Name);
  ClearModuleOutput();
  AppendModuleOutput("[*] Starting: " + Name + "\n");
  AegisNT::SubmitOperation("Module / " + Name, [Entry, Instance, Name](AegisNT::OperationTask &Task) {
    struct RunCleanup {
      AegisNT::OperationTask &Task;
      ~RunCleanup() {
        Task.SetCancelHandler({}, false);
        RunningModulePath.clear();
        ModuleRunning = false;
        AegisNT::Tui::MarkMutated();
      }
    } Cleanup{Task};
    Task.SetRequest({{"operation", "module.run"}, {"path", QString::fromStdString(Entry->Path)}, {"supportsCancel", Entry->SupportsCancel}});
    const auto Cancel = reinterpret_cast<void (*)()>(GetProcAddress(Entry->Handle, "StopModule"));
    Task.SetCancelHandler(Cancel ? std::function<void()>([Cancel] { Cancel(); }) : std::function<void()>{}, Cancel != nullptr);
    if (Task.IsCancelled())
      return;
    bool Ok = false;
    QString Failure;
    const std::string Captured = Module::CaptureOutputStreaming(
        [&] {
          DWORD SehCode = ERROR_SUCCESS;
          try {
            if (!InvokeModuleWithSeh(Instance, &Ok, &SehCode))
              Failure = QString("[!] Module raised SEH exception 0x%1.\n")
                            .arg(static_cast<qulonglong>(SehCode), 8, 16,
                                 QLatin1Char('0'))
                            .toUpper();
          } catch (...) {
            Failure = "[!] Module raised a C++ exception.\n";
          }
        },
        [](const std::string &Chunk) {
          static thread_local QByteArray Carry;
          AppendModuleOutput(DecodeConsoleChunk(
              Carry,
              QByteArray(Chunk.data(), static_cast<qsizetype>(Chunk.size()))));
        });
    if (!Failure.isEmpty())
      AppendModuleOutput(Failure);
    if (Captured.empty() && !Ok && Failure.isEmpty())
      AppendModuleOutput("[!] Module returned failure without output.\n");
    AppendModuleOutput(QString("[*] Finished: %1\n").arg(Ok ? "OK" : "FAILED"));
    AegisNT::OperationItemResult Result; Result.Target = QString::fromStdString(Entry->Path); Result.Method = "module.run";
    Result.Succeeded = Ok && Failure.isEmpty(); Result.State = Result.Succeeded ? "Completed" : "Failed"; Result.Detail = Failure;
    Task.AddResult(Result);
  });
  return true;
}
