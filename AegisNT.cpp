// ============================================================
// AegisNT 主程序入口（单翻译单元）
// ------------------------------------------------------------
// 本文件采用合并编译方式组织：通过 #include 并入 Source/ZZKEEP0000440000ZZ/Pages/
// 各页面实现、Source/Core 的配置/负载/模块运行时、Platform/ 的
// 驱动调用封装等，最终形成单一 main() 可执行文件。
// 全局共享状态集中在 AegisNT::ApplicationContext()（见
// Source/AppContext.h），页面之间通过该上下文与事件监听器解耦。
// ============================================================
#include "Source/UI/Pages/MemoryRangeEditor.h"
#include <QAction>
#include <QApplication>
#include <QCache>
#include <QClipboard>
#include <QComboBox>
#include <QCompleter>
#include <QCryptographicHash>
#include <QCloseEvent>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileIconProvider>
#include <QFileSystemModel>
#include <QFont>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QHeaderView>
#include <QHideEvent>
#include <QHostAddress>
#include <QImageReader>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QLocale>
#include <QMessageBox>
#include <QMetaProperty>
#include <QMoveEvent>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QEventLoop>
#include <QMouseEvent>
#include <QWindow>
#include <QStringConverter>
#include <functional>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPaintEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QProcess>
#include <QProcessEnvironment>
#include <QProgressBar>
#include <QAbstractNativeEventFilter>
#include <QKeySequenceEdit>
#include <QRandomGenerator>
#include <QUuid>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QSet>
#include <QSystemTrayIcon>
#include <QMessageAuthenticationCode>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStandardItemModel>
#include <QStorageInfo>
#include <QStyle>
#include <QSysInfo>
#include <QTabWidget>
#include <QTableWidgetItem>
#include <QTcpSocket>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextEdit>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QTreeView>
#include <QTreeWidget>
#include <QUrl>
#include <QMenu>
#include <QVBoxLayout>
#include <QVersionNumber>

#include <QFluent/CardWidget.h>
#include <QFluent/CheckBox.h>
#include <QFluent/ComboBox.h>
#include <QFluent/DateTime/DatePicker.h>
#include <QFluent/DateTime/TimePicker.h>
#include <QFluent/Dialog/ColorDialog.h>
#include <QFluent/Dialog/MessageBoxBase.h>
#include <QFluent/Dialog/MessageDialog.h>
#include <QFluent/Menu/RoundMenu.h>
#include <QFluent/FluentIcon.h>
#include <QFluent/IconWidget.h>
#include <QFluent/InfoBar.h>
#include <QFluent/Label.h>
#include <QFluent/LineEdit.h>
#include <QFluent/ListView.h>
#include <QFluent/Menu/RoundMenu.h>
#include <QFluent/MultiViewComboBox.h>
#include <QFluent/Navigation/NavigationPanel.h>
#include <QFluent/Navigation/Pivot.h>
#include <QFluent/Navigation/NavigationWidget.h>
#include <QFluent/Progress/IndeterminateProgressRing.h>
#include <QFluent/PushButton.h>
#include <QFluent/ScrollArea.h>
#include <QFluent/ScrollBar.h>
#include <QFluent/Slider.h>
#include <QFluent/SpinBox.h>
#include <QFluent/Splitter.h>
#include <QFluent/StackedWidget.h>
#include <QFluent/SwitchButton.h>
#include <QFluent/TabBar.h>
#include <QFluent/TableView.h>
#include <QFluent/TextEdit.h>
#include <QFluent/Theme.h>
#include <QFluent/ToolButton.h>

#include <QWKWidgets/widgetwindowagent.h>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <format>
#include <winsock2.h>
#include <windows.h>
#include <wmistr.h>
#include <ws2tcpip.h>
#include <iphlpapi.h>
#include <psapi.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <winioctl.h>
#include <winternl.h>
#include <dbghelp.h>
#include <wtsapi32.h>
#include <netfw.h>
#include <sddl.h>
#include <tlhelp32.h>
#include <userenv.h>
#include <wincodec.h>
#ifdef ERROR
#undef ERROR
#endif

#include "Module/ModuleBase.h"
#include "Module/ModuleTypes.h"
#include "Module/OutputCapture.h"
#include "Platform/AegisDiskCall.h"
#include "Platform/DllInject.h"
#include "Platform/DllMonitor.h"
#include "Platform/DriverControl.h"
#include "Platform/ETWMonitor.h"
#include "Platform/GetPEB.h"
#include "Platform/HttpCapture.h"
#include "Platform/AegisSentinelCall.h"
#include "Platform/AegisCoreCall.h"
#include "Platform/NetMon.h"
#include "Platform/ProcessCtl.h"
#include "Platform/ProcessEfficiency.h"
#include "Platform/UserProcessCtl.h"
#include "Platform/UserSecurityInfo.h"
#include "Source/AppContext.h"
#include "Source/Core/Configuration/ServerEndpoints.h"
#include "Source/Core/Runtime/AsyncStartupTask.h"
#include "Source/Core/Runtime/PerformancePolicy.h"
#include "Source/Core/Runtime/RuntimePaths.h"
#include "Source/Core/Runtime/AegisEntry.h"
#ifdef AEGIS_DLL_BUILD
// DLL 形态专属：注入参数通道 / 迟到参数回调 / Inject.log 诊断。
#include "Source/Core/Runtime/AegisDllHost.h"
#endif
#include "Source/UI/Common/FontSettings.h"
#include "Source/UI/Common/RuntimeLanguage.h"
#include "Source/UI/Common/WorkspaceTray.h"
#include "Source/Services/OperationTasks.h"
#include "Source/Services/BackgroundWorkers.h"
#include "Source/Services/FileOperationService.h"
#include "Source/UI/Common/Widgets/OperationModeDialog.h"
#include "Source/Services/SystemOperations.h"
#include "Source/Services/MemoryScan.h"
#include "Source/Services/ModuleManifest.h"
#include "Source/Core/Module/ModuleService.h"
#include "Source/UI/Common/Base/PageBase.h"
#include "Source/UI/Common/Widgets/RefreshControl.h"
#include "Source/UI/Common/Widgets/DebouncedSearchEdit.h"
#include "Source/UI/Common/Widgets/SettingsSearch.h"
#include "Source/UI/Common/Widgets/FluentCompatibility.h"
#include "Source/UI/Common/Widgets/NlWorkspace.h"
#include "Source/UI/Common/Widgets/NlQtBridge.h"
#include "Source/UI/Common/Widgets/FluentTitleBar.h"
#include "Source/UI/Common/Widgets/LiquidGlassFrame.h"
#include "Source/UI/Common/Widgets/DynamicIsland.h"
#include "Source/UI/Common/Widgets/VisualModuleList.h"
#include "Source/UI/Common/Widgets/VisualOverlayModule.h"
#include "Platform/CpuUsageSampler.h"
#include "Source/UI/Common/Widgets/ThemeBackdrop.h"
#include "Platform/LiquidGlassBackdrop.h"
#include "Source/UI/Pages/KernelResearch.h"
#include "Source/UI/Pages/KernelDiagnosticsPage.h"
#include "Source/Services/KernelDebugService.h"
#include "Source/UI/Pages/MemoryWorkbenchPage.h"
#include "Source/UI/Pages/HandleAccessData.h"
#include "Source/UI/Pages/PageFactory.h"
#include "Source/UI/Pages/PageRegistry.h"
#include <openssl/applink.c>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <clocale>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <deque>
#include <filesystem>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <fcntl.h>
#include <io.h>

#include <openssl/evp.h>
#include <openssl/rand.h>

// 控制台前端头文件：必须在全局作用域包含（系统头不能落进匿名命名空间，
// 否则 <span> 那类模板实例化会编译失败）。
// 实现在 Source/Tui/*.cpp，由本文件在匿名命名空间关闭之后合并编译包含，
// 因此这里只拿到声明，main() / ZZKEEP0000480000ZZ / .inc 助手可以提前调用。
#include "Source/Tui/TuiAsync.h"
#include "Source/Tui/TuiConsole.h"
#include "Source/Tui/TuiCore.h"
#include "Source/Tui/TuiPages.h"
#include "Source/Tui/TuiSync.h"
#include "Source/Tui/TuiWidgets.h"
#include "Source/UI/Chat/ChatWindow.h"

#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Dwmapi.lib")
#pragma comment(lib, "Wtsapi32.lib")
#pragma comment(lib, "Userenv.lib")
#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "Windowscodecs.lib")
#pragma comment(lib, "Dbghelp.lib")

using AegisNT::FluentFileDialog;
using AegisNT::FluentInputDialog;
using AegisNT::FluentKeySequenceEdit;
using AegisNT::FluentTreeView;
using AegisNT::FluentTreeWidget;

namespace {

QImage LoadImageWithWic(const QString &Path) {
  IWICImagingFactory *Factory = nullptr;
  HRESULT Hr =
      CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                       IID_PPV_ARGS(&Factory));
  if (FAILED(Hr) || !Factory)
    return {};

  IWICBitmapDecoder *Decoder = nullptr;
  Hr = Factory->CreateDecoderFromFilename(
      reinterpret_cast<LPCWSTR>(Path.utf16()), nullptr, GENERIC_READ,
      WICDecodeMetadataCacheOnLoad, &Decoder);
  if (FAILED(Hr) || !Decoder) {
    Factory->Release();
    return {};
  }

  IWICBitmapFrameDecode *Frame = nullptr;
  Hr = Decoder->GetFrame(0, &Frame);
  if (FAILED(Hr) || !Frame) {
    Decoder->Release();
    Factory->Release();
    return {};
  }

  IWICFormatConverter *Converter = nullptr;
  Hr = Factory->CreateFormatConverter(&Converter);
  if (FAILED(Hr) || !Converter) {
    Frame->Release();
    Decoder->Release();
    Factory->Release();
    return {};
  }

  Hr = Converter->Initialize(Frame, GUID_WICPixelFormat32bppPBGRA,
                             WICBitmapDitherTypeNone, nullptr, 0.0,
                             WICBitmapPaletteTypeCustom);
  UINT Width = 0;
  UINT Height = 0;
  if (SUCCEEDED(Hr))
    Hr = Converter->GetSize(&Width, &Height);

  QImage Image;
  if (SUCCEEDED(Hr) && Width > 0 && Height > 0) {
    Image = QImage(static_cast<int>(Width), static_cast<int>(Height),
                   QImage::Format_ARGB32_Premultiplied);
    if (Image.isNull() ||
        FAILED(Converter->CopyPixels(
            nullptr, static_cast<UINT>(Image.bytesPerLine()),
            static_cast<UINT>(Image.sizeInBytes()), Image.bits()))) {
      Image = QImage();
    }
  }

  Converter->Release();
  Frame->Release();
  Decoder->Release();
  Factory->Release();
  return Image;
}

#ifndef DIRECTORY_QUERY
#define DIRECTORY_QUERY 0x0001
#endif

#ifndef STATUS_NO_MORE_ENTRIES
#define STATUS_NO_MORE_ENTRIES ((NTSTATUS)0x8000001AL)
#endif

struct PublicObjectDirectoryInformation {
  UNICODE_STRING Name;
  UNICODE_STRING TypeName;
};

using SystemCallNameMap = std::map<ULONG, QString>;

QString SessionStateText(ULONG State) {
  switch (static_cast<WTS_CONNECTSTATE_CLASS>(State)) {
  case WTSActive:
    return "Active";
  case WTSConnected:
    return "Connected";
  case WTSConnectQuery:
    return "ConnectQuery";
  case WTSShadow:
    return "Shadow";
  case WTSDisconnected:
    return "Disconnected";
  case WTSIdle:
    return "Idle";
  case WTSListen:
    return "Listen";
  case WTSReset:
    return "Reset";
  case WTSDown:
    return "Down";
  case WTSInit:
    return "Init";
  default:
    return QString("State %1").arg(State);
  }
}

ULONG ParsePortValue(const QString &Ports) {
  if (Ports.isEmpty())
    return 0;
  const QString FirstToken =
      Ports.split(',', Qt::SkipEmptyParts).value(0).trimmed();
  if (FirstToken.isEmpty() || FirstToken == "*" || FirstToken == "RPC" ||
      FirstToken == "IPHTTPS")
    return 0;
  const QString RangeStart =
      FirstToken.split('-', Qt::SkipEmptyParts).value(0).trimmed();
  bool Ok = false;
  const uint Port = RangeStart.toUInt(&Ok);
  return Ok ? static_cast<ULONG>(Port) : 0;
}

std::map<ULONG, ULONG> BuildSessionProcessCounts() {
  std::map<ULONG, ULONG> Counts;
  HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
  if (Snapshot == INVALID_HANDLE_VALUE)
    return Counts;

  PROCESSENTRY32W Entry{};
  Entry.dwSize = sizeof(Entry);
  if (Process32FirstW(Snapshot, &Entry)) {
    do {
      DWORD SessionId = 0;
      if (ProcessIdToSessionId(Entry.th32ProcessID, &SessionId))
        ++Counts[static_cast<ULONG>(SessionId)];
    } while (Process32NextW(Snapshot, &Entry));
  }
  CloseHandle(Snapshot);
  return Counts;
}

bool EnumerateSessionsFallback(
    std::vector<std::tuple<ULONG, ULONG, ULONG, QString>> &Entries) {
  PWTS_SESSION_INFOW Sessions = nullptr;
  DWORD Count = 0;
  if (!WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &Sessions,
                             &Count))
    return false;

  const std::map<ULONG, ULONG> ProcessCounts = BuildSessionProcessCounts();
  for (DWORD Index = 0; Index < Count; ++Index) {
    const WTS_SESSION_INFOW &Session = Sessions[Index];
    QString WinStation = Session.pWinStationName
                             ? QString::fromWCharArray(Session.pWinStationName)
                             : QString();
    if (WinStation.isEmpty()) {
      LPWSTR Buffer = nullptr;
      DWORD Bytes = 0;
      if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE,
                                      Session.SessionId, WTSWinStationName,
                                      &Buffer, &Bytes) &&
          Buffer) {
        WinStation = QString::fromWCharArray(Buffer);
        WTSFreeMemory(Buffer);
      }
    }
    Entries.emplace_back(
        static_cast<ULONG>(Session.SessionId),
        static_cast<ULONG>(Session.State),
        ProcessCounts.contains(static_cast<ULONG>(Session.SessionId))
            ? ProcessCounts.at(static_cast<ULONG>(Session.SessionId))
            : 0,
        WinStation);
  }
  WTSFreeMemory(Sessions);
  return true;
}

bool DisconnectSessionFallback(ULONG SessionId, bool Wait = false) {
  return WTSDisconnectSession(WTS_CURRENT_SERVER_HANDLE, SessionId,
                              Wait ? TRUE : FALSE) != FALSE;
}

bool SendSessionMessageFallback(ULONG SessionId, const QString &Title,
                                const QString &Message, ULONG Style,
                                ULONG TimeoutSeconds, bool Wait,
                                DWORD *Response = nullptr) {
  DWORD LocalResponse = 0;
  const BOOL Success = WTSSendMessageW(
      WTS_CURRENT_SERVER_HANDLE, SessionId,
      const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(Title.utf16())),
      static_cast<DWORD>(Title.size() * sizeof(wchar_t)),
      const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(Message.utf16())),
      static_cast<DWORD>(Message.size() * sizeof(wchar_t)), Style,
      TimeoutSeconds, &LocalResponse, Wait ? TRUE : FALSE);
  if (Response)
    *Response = LocalResponse;
  return Success != FALSE;
}

bool LaunchProcessInSession(ULONG SessionId, const QString &ExecutablePath,
                            const QString &Arguments, bool ShowWindow,
                            DWORD *ProcessId = nullptr) {
  if (ProcessId)
    *ProcessId = 0;
  const QString Path = ExecutablePath.trimmed();
  if (Path.isEmpty() || !QFileInfo::exists(Path)) {
    SetLastError(ERROR_FILE_NOT_FOUND);
    return false;
  }

  HANDLE ImpersonationToken = nullptr;
  if (!WTSQueryUserToken(SessionId, &ImpersonationToken))
    return false;

  HANDLE PrimaryToken = nullptr;
  const BOOL DuplicateOk = DuplicateTokenEx(
      ImpersonationToken,
      TOKEN_ASSIGN_PRIMARY | TOKEN_DUPLICATE | TOKEN_QUERY |
          TOKEN_ADJUST_DEFAULT | TOKEN_ADJUST_SESSIONID,
      nullptr, SecurityIdentification, TokenPrimary, &PrimaryToken);
  const DWORD DuplicateError = DuplicateOk ? ERROR_SUCCESS : GetLastError();
  CloseHandle(ImpersonationToken);
  if (!DuplicateOk) {
    SetLastError(DuplicateError);
    return false;
  }

  STARTUPINFOW StartupInfo{};
  StartupInfo.cb = sizeof(StartupInfo);
  StartupInfo.lpDesktop = const_cast<LPWSTR>(L"winsta0\\default");
  StartupInfo.dwFlags = STARTF_USESHOWWINDOW;
  StartupInfo.wShowWindow = ShowWindow ? SW_SHOWNORMAL : SW_HIDE;

  PROCESS_INFORMATION ProcessInfo{};
  QString CommandLine = QDir::toNativeSeparators(Path);
  CommandLine = "\"" + CommandLine + "\"";
  if (!Arguments.trimmed().isEmpty())
    CommandLine += " " + Arguments.trimmed();
  std::wstring MutableCommandLine = CommandLine.toStdWString();
  std::wstring MutableApplication =
      QDir::toNativeSeparators(Path).toStdWString();

  const BOOL CreateOk = CreateProcessAsUserW(
      PrimaryToken, MutableApplication.c_str(), MutableCommandLine.data(),
      nullptr, nullptr, FALSE, CREATE_NEW_CONSOLE, nullptr, nullptr,
      &StartupInfo, &ProcessInfo);
  const DWORD CreateError = CreateOk ? ERROR_SUCCESS : GetLastError();
  CloseHandle(PrimaryToken);
  if (!CreateOk) {
    SetLastError(CreateError);
    return false;
  }

  if (ProcessId)
    *ProcessId = ProcessInfo.dwProcessId;
  CloseHandle(ProcessInfo.hThread);
  CloseHandle(ProcessInfo.hProcess);
  SetLastError(ERROR_SUCCESS);
  return true;
}

bool EnumerateFirewallRulesFallback(
    std::vector<std::tuple<QString, ULONG, ULONG, ULONG, QString>> &Entries) {
  const HRESULT InitHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool CoInitialized = SUCCEEDED(InitHr);
  const bool ComReady = SUCCEEDED(InitHr) || InitHr == RPC_E_CHANGED_MODE;
  if (!ComReady)
    return false;

  INetFwPolicy2 *Policy = nullptr;
  HRESULT Hr = CoCreateInstance(__uuidof(NetFwPolicy2), nullptr,
                                CLSCTX_INPROC_SERVER, __uuidof(INetFwPolicy2),
                                reinterpret_cast<void **>(&Policy));
  if (FAILED(Hr)) {
    if (CoInitialized)
      CoUninitialize();
    return false;
  }

  INetFwRules *Rules = nullptr;
  Hr = Policy->get_Rules(&Rules);
  if (FAILED(Hr) || Rules == nullptr) {
    Policy->Release();
    if (CoInitialized)
      CoUninitialize();
    return false;
  }

  IUnknown *EnumUnknown = nullptr;
  Hr = Rules->get__NewEnum(&EnumUnknown);
  if (FAILED(Hr) || EnumUnknown == nullptr) {
    Rules->Release();
    Policy->Release();
    if (CoInitialized)
      CoUninitialize();
    return false;
  }

  IEnumVARIANT *Enum = nullptr;
  Hr = EnumUnknown->QueryInterface(IID_PPV_ARGS(&Enum));
  EnumUnknown->Release();
  if (FAILED(Hr) || Enum == nullptr) {
    Rules->Release();
    Policy->Release();
    if (CoInitialized)
      CoUninitialize();
    return false;
  }

  VARIANT Variant;
  VariantInit(&Variant);
  ULONG Added = 0;
  while (Enum->Next(1, &Variant, nullptr) == S_OK) {
    if (Variant.vt == VT_DISPATCH && Variant.pdispVal != nullptr) {
      INetFwRule *Rule = nullptr;
      if (SUCCEEDED(Variant.pdispVal->QueryInterface(
              __uuidof(INetFwRule), reinterpret_cast<void **>(&Rule))) &&
          Rule != nullptr) {
        BSTR Name = nullptr;
        BSTR LocalPorts = nullptr;
        NET_FW_ACTION Action = NET_FW_ACTION_BLOCK;
        long Protocol = 0;
        VARIANT_BOOL Enabled = VARIANT_FALSE;
        NET_FW_RULE_DIRECTION Direction = NET_FW_RULE_DIR_IN;

        Rule->get_Name(&Name);
        Rule->get_Action(&Action);
        Rule->get_Protocol(&Protocol);
        Rule->get_LocalPorts(&LocalPorts);
        Rule->get_Enabled(&Enabled);
        Rule->get_Direction(&Direction);

        const QString NameText =
            Name ? QString::fromWCharArray(Name) : QString();
        const QString PortsText =
            LocalPorts ? QString::fromWCharArray(LocalPorts) : QString();
        const QString StateText =
            QString("%1 / %2")
                .arg(Enabled == VARIANT_TRUE ? "Enabled" : "Disabled")
                .arg(Direction == NET_FW_RULE_DIR_OUT ? "Outbound" : "Inbound");
        Entries.emplace_back(
            NameText, static_cast<ULONG>(Action == NET_FW_ACTION_ALLOW ? 1 : 0),
            static_cast<ULONG>(Protocol), ParsePortValue(PortsText), StateText);
        ++Added;

        if (Name)
          SysFreeString(Name);
        if (LocalPorts)
          SysFreeString(LocalPorts);
        Rule->Release();
      }
    }
    VariantClear(&Variant);
  }

  Enum->Release();
  Rules->Release();
  Policy->Release();
  if (CoInitialized)
    CoUninitialize();
  return Added > 0;
}

bool WithFirewallPolicy(const std::function<bool(INetFwPolicy2 *)> &Callback) {
  const HRESULT InitHr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
  const bool CoInitialized = SUCCEEDED(InitHr);
  const bool ComReady = SUCCEEDED(InitHr) || InitHr == RPC_E_CHANGED_MODE;
  if (!ComReady)
    return false;
  INetFwPolicy2 *Policy = nullptr;
  const HRESULT Hr = CoCreateInstance(
      __uuidof(NetFwPolicy2), nullptr, CLSCTX_INPROC_SERVER,
      __uuidof(INetFwPolicy2), reinterpret_cast<void **>(&Policy));
  if (FAILED(Hr) || Policy == nullptr) {
    if (CoInitialized)
      CoUninitialize();
    return false;
  }
  const bool Result = Callback(Policy);
  Policy->Release();
  if (CoInitialized)
    CoUninitialize();
  return Result;
}

bool AddFirewallRuleFallback(const QString &Name, ULONG Action, ULONG Protocol,
                             ULONG Port) {
  return WithFirewallPolicy([&](INetFwPolicy2 *Policy) {
    INetFwRules *Rules = nullptr;
    if (FAILED(Policy->get_Rules(&Rules)) || Rules == nullptr)
      return false;

    INetFwRule *Rule = nullptr;
    const HRESULT CreateHr = CoCreateInstance(
        __uuidof(NetFwRule), nullptr, CLSCTX_INPROC_SERVER,
        __uuidof(INetFwRule), reinterpret_cast<void **>(&Rule));
    if (FAILED(CreateHr) || Rule == nullptr) {
      Rules->Release();
      return false;
    }

    const std::wstring RuleName = Name.toStdWString();
    const std::wstring PortText = std::to_wstring(Port);
    BSTR NameBstr = SysAllocString(RuleName.c_str());
    BSTR PortBstr = SysAllocString(PortText.c_str());
    BSTR DescriptionBstr = SysAllocString(L"AegisNT firewall rule");
    Rule->put_Name(NameBstr);
    Rule->put_Description(DescriptionBstr);
    Rule->put_Protocol(static_cast<long>(Protocol));
    Rule->put_LocalPorts(PortBstr);
    Rule->put_Action(Action == 0 ? NET_FW_ACTION_BLOCK : NET_FW_ACTION_ALLOW);
    Rule->put_Direction(NET_FW_RULE_DIR_IN);
    Rule->put_Profiles(NET_FW_PROFILE2_ALL);
    Rule->put_Enabled(VARIANT_TRUE);
    const HRESULT AddHr = Rules->Add(Rule);

    SysFreeString(NameBstr);
    SysFreeString(PortBstr);
    SysFreeString(DescriptionBstr);
    Rule->Release();
    Rules->Release();
    return SUCCEEDED(AddHr);
  });
}

bool RemoveFirewallRuleFallback(const QString &Name) {
  return WithFirewallPolicy([&](INetFwPolicy2 *Policy) {
    INetFwRules *Rules = nullptr;
    if (FAILED(Policy->get_Rules(&Rules)) || Rules == nullptr)
      return false;
    const std::wstring RuleName = Name.toStdWString();
    BSTR NameBstr = SysAllocString(RuleName.c_str());
    const HRESULT Hr = Rules->Remove(NameBstr);
    SysFreeString(NameBstr);
    Rules->Release();
    return SUCCEEDED(Hr);
  });
}

bool SetFirewallRuleEnabledFallback(const QString &Name, bool Enabled) {
  return WithFirewallPolicy([&](INetFwPolicy2 *Policy) {
    INetFwRules *Rules = nullptr;
    if (FAILED(Policy->get_Rules(&Rules)) || Rules == nullptr)
      return false;
    const std::wstring RuleName = Name.toStdWString();
    BSTR NameBstr = SysAllocString(RuleName.c_str());
    INetFwRule *Rule = nullptr;
    const HRESULT ItemHr = Rules->Item(NameBstr, &Rule);
    SysFreeString(NameBstr);
    Rules->Release();
    if (FAILED(ItemHr) || Rule == nullptr)
      return false;
    const HRESULT Hr =
        Rule->put_Enabled(Enabled ? VARIANT_TRUE : VARIANT_FALSE);
    Rule->Release();
    return SUCCEEDED(Hr);
  });
}

bool QueryDirectorySyncObjects(
    const wchar_t *Path, ULONG DirectoryId,
    std::vector<std::tuple<QString, QString, ULONG>> &Entries) {
  using NtOpenDirectoryObjectFn =
      NTSTATUS(NTAPI *)(PHANDLE, ACCESS_MASK, POBJECT_ATTRIBUTES);
  using NtQueryDirectoryObjectFn =
      NTSTATUS(NTAPI *)(HANDLE, PVOID, ULONG, BOOLEAN, BOOLEAN, PULONG, PULONG);

  static const NtOpenDirectoryObjectFn NtOpenDirectoryObjectPtr =
      reinterpret_cast<NtOpenDirectoryObjectFn>(GetProcAddress(
          GetModuleHandleW(L"ntdll.dll"), "NtOpenDirectoryObject"));
  static const NtQueryDirectoryObjectFn NtQueryDirectoryObjectPtr =
      reinterpret_cast<NtQueryDirectoryObjectFn>(GetProcAddress(
          GetModuleHandleW(L"ntdll.dll"), "NtQueryDirectoryObject"));
  if (NtOpenDirectoryObjectPtr == nullptr ||
      NtQueryDirectoryObjectPtr == nullptr)
    return false;

  UNICODE_STRING DirName;
  DirName.Buffer = const_cast<PWSTR>(Path);
  DirName.Length = static_cast<USHORT>(wcslen(Path) * sizeof(wchar_t));
  DirName.MaximumLength = DirName.Length + sizeof(wchar_t);
  OBJECT_ATTRIBUTES Attributes;
  InitializeObjectAttributes(&Attributes, &DirName, OBJ_CASE_INSENSITIVE,
                             nullptr, nullptr);

  HANDLE Directory = nullptr;
  if (NtOpenDirectoryObjectPtr(&Directory, DIRECTORY_QUERY, &Attributes) < 0)
    return false;

  bool Added = false;
  ULONG Context = 0;
  BOOLEAN Restart = TRUE;
  BYTE Buffer[8192];
  for (;;) {
    ULONG Returned = 0;
    const NTSTATUS Status = NtQueryDirectoryObjectPtr(
        Directory, Buffer, sizeof(Buffer), TRUE, Restart, &Context, &Returned);
    if (Status == STATUS_NO_MORE_ENTRIES)
      break;
    if (Status < 0)
      break;
    Restart = FALSE;

    const auto *Info =
        reinterpret_cast<const PublicObjectDirectoryInformation *>(Buffer);
    if (Info->Name.Buffer == nullptr || Info->TypeName.Buffer == nullptr)
      continue;

    const QString Type = QString::fromWCharArray(
        Info->TypeName.Buffer, Info->TypeName.Length / sizeof(wchar_t));
    if (!Type.startsWith("Mutant", Qt::CaseInsensitive) &&
        !Type.startsWith("Event", Qt::CaseInsensitive) &&
        !Type.startsWith("Semaphore", Qt::CaseInsensitive))
      continue;

    const QString Name = QString::fromWCharArray(
        Info->Name.Buffer, Info->Name.Length / sizeof(wchar_t));
    Entries.emplace_back(Name, Type, DirectoryId);
    Added = true;
  }

  CloseHandle(Directory);
  return Added;
}

bool EnumerateSyncObjectsFallback(
    std::vector<std::tuple<QString, QString, ULONG>> &Entries) {
  bool Success = QueryDirectorySyncObjects(L"\\BaseNamedObjects", 0, Entries);
  DWORD SessionId = 0;
  if (ProcessIdToSessionId(GetCurrentProcessId(), &SessionId) &&
      SessionId != 0) {
    const std::wstring SessionPath =
        std::format(L"\\Sessions\\{}\\BaseNamedObjects", SessionId);
    Success =
        QueryDirectorySyncObjects(SessionPath.c_str(), 1, Entries) || Success;
  }
  return Success;
}

SystemCallNameMap ParseSystemCallNames(HMODULE Module, const char *Prefix,
                                       bool ShadowTable = false) {
  SystemCallNameMap Names;
  if (!Module)
    return Names;

  const auto *Base = reinterpret_cast<const BYTE *>(Module);
  const auto *DosHeader = reinterpret_cast<const IMAGE_DOS_HEADER *>(Base);
  if (DosHeader->e_magic != IMAGE_DOS_SIGNATURE)
    return Names;
  const auto *NtHeaders =
      reinterpret_cast<const IMAGE_NT_HEADERS *>(Base + DosHeader->e_lfanew);
  if (NtHeaders->Signature != IMAGE_NT_SIGNATURE)
    return Names;
  const IMAGE_DATA_DIRECTORY &Directory =
      NtHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
  if (!Directory.VirtualAddress)
    return Names;

  const auto *Exports = reinterpret_cast<const IMAGE_EXPORT_DIRECTORY *>(
      Base + Directory.VirtualAddress);
  const auto *NameRvas =
      reinterpret_cast<const DWORD *>(Base + Exports->AddressOfNames);
  const auto *Ordinals =
      reinterpret_cast<const WORD *>(Base + Exports->AddressOfNameOrdinals);
  const auto *FunctionRvas =
      reinterpret_cast<const DWORD *>(Base + Exports->AddressOfFunctions);
  const size_t PrefixLength = std::strlen(Prefix);
  for (DWORD ExportIndex = 0; ExportIndex < Exports->NumberOfNames;
       ++ExportIndex) {
    const char *Name =
        reinterpret_cast<const char *>(Base + NameRvas[ExportIndex]);
    if (std::strncmp(Name, Prefix, PrefixLength) != 0)
      continue;
    const DWORD FunctionRva = FunctionRvas[Ordinals[ExportIndex]];
    if (FunctionRva >= Directory.VirtualAddress &&
        FunctionRva < Directory.VirtualAddress + Directory.Size)
      continue;
    const BYTE *Stub = Base + FunctionRva;
    for (size_t Offset = 0; Offset + 5 <= 32; ++Offset) {
      if (Stub[Offset] != 0xB8)
        continue;
      ULONG ServiceIndex = 0;
      std::memcpy(&ServiceIndex, Stub + Offset + 1, sizeof(ServiceIndex));
      if (ShadowTable)
        ServiceIndex &= 0x0FFF;
      Names.emplace(ServiceIndex, QString::fromLatin1(Name));
      break;
    }
  }
  return Names;
}

const SystemCallNameMap &ServiceNamesForTable(int TableKind) {
  static const SystemCallNameMap SsdtNames =
      ParseSystemCallNames(GetModuleHandleW(L"ntdll.dll"), "Nt");
  static const HMODULE Win32uModule = LoadLibraryW(L"win32u.dll");
  static const SystemCallNameMap ShadowSsdtNames =
      ParseSystemCallNames(Win32uModule, "Nt", true);
  return TableKind == SYSTEM_TABLE_KIND_SSDT ? SsdtNames : ShadowSsdtNames;
}

QString IdtVectorName(ULONG Vector) {
  static const std::array<const char *, 22> ExceptionNames{
      "Divide Error",
      "Debug",
      "NMI Interrupt",
      "Breakpoint",
      "Overflow",
      "BOUND Range Exceeded",
      "Invalid Opcode",
      "Device Not Available",
      "Double Fault",
      "Coprocessor Segment Overrun",
      "Invalid TSS",
      "Segment Not Present",
      "Stack-Segment Fault",
      "General Protection Fault",
      "Page Fault",
      "Reserved",
      "x87 Floating-Point Exception",
      "Alignment Check",
      "Machine Check",
      "SIMD Floating-Point Exception",
      "Virtualization Exception",
      "Control Protection Exception"};
  if (Vector < ExceptionNames.size())
    return QString::fromLatin1(ExceptionNames[Vector]);
  if (Vector >= 0x20 && Vector <= 0x2F)
    return QString("Hardware IRQ %1").arg(Vector - 0x20);
  if (Vector == 0x80)
    return "Legacy System Call";
  return QString("Interrupt Gate 0x%1")
      .arg(Vector, 2, 16, QLatin1Char('0'))
      .toUpper();
}

QString GdtDescriptorName(ULONG Index) {
  switch (Index) {
  case 0:
    return "Null Descriptor";
  case 1:
    return "Kernel Code Segment";
  case 2:
    return "Kernel Data Segment";
  case 3:
    return "User Data Segment";
  case 4:
    return "User Code Segment";
  case 5:
    return "TSS Descriptor Low";
  case 6:
    return "TSS Descriptor High";
  default:
    return QString("GDT Selector 0x%1")
        .arg(Index * 8, 4, 16, QLatin1Char('0'))
        .toUpper();
  }
}

QString SystemTableEntryName(int TableKind, const SYSTEM_TABLE_ENTRY &Entry) {
  if (TableKind == SYSTEM_TABLE_KIND_IDT)
    return IdtVectorName(Entry.Index);
  if (TableKind == SYSTEM_TABLE_KIND_IO_TIMER) {
    static const std::array<const char *, 4> TimerNames{
        "KUSER_SHARED_DATA", "SystemTime", "InterruptTime", "TickCount"};
    return Entry.Index < TimerNames.size()
               ? QString::fromLatin1(TimerNames[Entry.Index])
               : QString("KUSER_SHARED_DATA field 0x%1")
                     .arg(Entry.Index, 0, 16)
                     .toUpper();
  }
  if (TableKind == SYSTEM_TABLE_KIND_SSDT ||
      TableKind == SYSTEM_TABLE_KIND_SHADOW_SSDT) {
    const SystemCallNameMap &Names = ServiceNamesForTable(TableKind);
    const auto Name = Names.find(Entry.Index);
    if (Name != Names.end())
      return Name->second;
    return QString("Unexported system service 0x%1")
        .arg(Entry.Index, 0, 16)
        .toUpper();
  }
  if (TableKind == SYSTEM_TABLE_KIND_GDT)
    return GdtDescriptorName(Entry.Index);
  return "Unknown table entry";
}

QString FormatPeTimeDateStamp(ULONG TimeDateStamp) {
  if (TimeDateStamp == 0)
    return "0";

  const QDateTime Time = QDateTime::fromSecsSinceEpoch(
      static_cast<qint64>(TimeDateStamp), Qt::UTC);
  if (!Time.isValid())
    return QString("0x%1")
        .arg(TimeDateStamp, 8, 16, QLatin1Char('0'))
        .toUpper();
  return QString("0x%1 | %2 UTC")
      .arg(TimeDateStamp, 8, 16, QLatin1Char('0'))
      .toUpper()
      .arg(Time.toString("yyyy-MM-dd HH:mm:ss"));
}

QString RandomInformationQuote() {
  static const std::array<const char *, 36> Quotes{
      "Stay curious. Small signals reveal the big picture.",
      "Good tools turn friction into momentum.",
      "Clarity first. Speed follows.",
      "Measure what changed before changing more.",
      "Quiet systems still leave useful traces.",
      "Precision is faster than repetition.",
      "A clean view makes hard problems smaller.",
      "Inspect deeply, act deliberately.",
      "Patterns appear when noise is given structure.",
      "Strong diagnostics are a form of leverage.",
      "Reliable workflows beat dramatic fixes.",
      "Every interface teaches a habit.",
      "Evidence reduces guesswork.",
      "Readable systems are easier to defend.",
      "Useful detail arrives before perfect detail.",
      "The fastest path is often the clearest one.",
      "Small observability wins compound quickly.",
      "Better defaults create calmer operations.",
      "Well-lit data leaves fewer blind corners.",
      "A stable baseline makes anomalies obvious.",
      "Context turns raw output into decisions.",
      "Good instrumentation shortens every investigation.",
      "Strong systems are legible under pressure.",
      "The right summary saves ten deeper clicks.",
      "Neat structure is a performance feature.",
      "Confidence comes from verifiable detail.",
      "Useful interfaces make important things visible.",
      "Diagnosis improves when the signal stays close.",
      "Simplicity scales better than cleverness.",
      "Healthy feedback loops keep systems honest.",
      "A clear trace is worth a fast guess.",
      "Consistency is a quiet kind of speed.",
      "The best tooling reduces hesitation.",
      "Tidy surfaces make complex internals approachable.",
      "Visibility is the first step toward control.",
      "Careful observation outperforms noisy reaction."};
  return QString::fromLatin1(Quotes[QRandomGenerator::global()->bounded(
      static_cast<int>(Quotes.size()))]);
}

constexpr int KSidebarWidth = 272;
const QColor KAccent("#40BEE6");
const QColor KAppBackground("#F5F5F9");
const QColor KSurfaceSoft("#EFEFF5");
const QColor KTextPrimary("#17171B");
const QColor KTextMuted("#626269");
const QString KApplicationVersion = "3.6.2";
auto &ApplicationState = AegisNT::ApplicationContext();
auto &Configuration = ApplicationState.Configuration;
auto &LanguageResources = ApplicationState.LanguageResources;
auto &ActiveLanguage = ApplicationState.ActiveLanguage;
auto &Account = ApplicationState.Account;
auto &ModulesScanned = ApplicationState.ModulesScanned;
auto &ModuleRunning = ApplicationState.ModuleRunning;
auto &RunningModulePath = ApplicationState.RunningModulePath;
auto &ConsoleTranscript = ApplicationState.ConsoleTranscript;
auto &ModuleTranscript = ApplicationState.ModuleTranscript;

QString MonitorTimestamp(const FILETIME &Timestamp);
QString MonitorTimestamp(const LARGE_INTEGER &Timestamp);

QString ConfigurationPath() {
  return AegisRuntimeDirPath() + "/Data/Config.json";
}

void AppendConsoleOutput(const QString &Text);
struct PerformancePolicyApplyResult {
  AegisNT::ApplicationPerformancePolicyResult State;
  QString Message;
};
PerformancePolicyApplyResult ApplyPerformancePolicy(
    const QString &PolicyKey);
PerformancePolicyApplyResult ApplyPerformancePolicy(
    const QString &PolicyKey, int CpuCapacityOverride);
QString ApplyConfiguredPerformancePolicy();
QString G_ActivePerformancePolicyKey = QStringLiteral("balanced");
std::function<QString(const QString &)> G_SetPerformancePolicy;
QString SetPerformancePolicy(const QString &PolicyKey);
bool SetPerformanceCpuCapacity(int Capacity, QString &Message);

#include "Source/Core/Runtime/Configuration.inc"

#include "Source/Core/Runtime/PayloadShell.inc"

#include "Source/Core/Runtime/ModuleRuntime.inc"

PerformancePolicyApplyResult ApplyPerformancePolicy(
    const QString &PolicyKey) {
  return ApplyPerformancePolicy(
      PolicyKey,
      ConfigurationValue("Performance", AegisNT::PerformanceCpuCapacityKey, 0).toInt());
}

PerformancePolicyApplyResult ApplyPerformancePolicy(
    const QString &PolicyKey, int CpuCapacityOverride) {
  const auto Result = AegisNT::ApplyApplicationPerformancePolicy(
      PolicyKey,
#ifdef AEGIS_DLL_BUILD
      false
#else
      true
#endif
      , CpuCapacityOverride
  );
  if (!Result.Applied) {
    QString Message = AegisNT::TranslateText(
        "The performance policy could not be applied.");
    Message += QStringLiteral(" Win32 %1").arg(Result.ErrorCode);
    if (Result.RollbackErrorCode != ERROR_SUCCESS)
      Message += QStringLiteral("; rollback failed with Win32 %1")
                     .arg(Result.RollbackErrorCode);
    return {Result, Message};
  }
  const int PolicyIndex = AegisNT::PerformancePolicyIndex(PolicyKey);
  G_ActivePerformancePolicyKey = QString::fromLatin1(
      AegisNT::PerformancePolicyOptions[PolicyIndex].Key);
  return {Result, {}};
}

QString ApplyConfiguredPerformancePolicy() {
  const QString RequestedKey =
      ConfigurationValue(AegisNT::PerformancePolicySection,
                         AegisNT::PerformancePolicyKey, "balanced")
          .toString();
  const QString PolicyKey = QString::fromLatin1(
      AegisNT::PerformancePolicyOptions[
          AegisNT::PerformancePolicyIndex(RequestedKey)]
          .Key);
  auto Applied = ApplyPerformancePolicy(PolicyKey);
  if (Applied.State.Applied) {
    QString Message;
    if (RequestedKey != PolicyKey)
      Message = AegisNT::TranslateText(
          "Unknown performance policy; Balanced is active.");
    if (!Applied.State.EcoQoSAvailable) {
      if (!Message.isEmpty())
        Message += QStringLiteral(" ");
#ifdef AEGIS_DLL_BUILD
      Message += AegisNT::TranslateText(
          "Host process scheduling was left unchanged; the operation task pool limit was updated.");
#else
      Message += AegisNT::TranslateText(
          "EcoQoS is unavailable; process priority and the operation task pool limit were updated.");
#endif
    }
    if (!Applied.Message.isEmpty()) {
      if (!Message.isEmpty())
        Message += QStringLiteral(" ");
      Message += Applied.Message;
    }
    return Message;
  }

  // A stored preference can become unavailable after an ZZKEEP0000490000ZZ/runtime change.
  // Keep the preference for the next run, but ensure the process starts with
  // the predictable Balanced baseline where possible.
  if (PolicyKey != QLatin1String("balanced")) {
    const auto Fallback = ApplyPerformancePolicy("balanced");
    QString Message = AegisNT::TranslateText(
        "The saved performance policy could not be applied; Balanced was selected.");
    Message += QStringLiteral(" Win32 %1").arg(Applied.State.ErrorCode);
    if (!Fallback.State.Applied)
      Message += QStringLiteral("; Balanced fallback failed with Win32 %1")
                     .arg(Fallback.State.ErrorCode);
    else if (!Fallback.Message.isEmpty())
      Message += QStringLiteral("; ") + Fallback.Message;
    if (Fallback.State.RollbackErrorCode != ERROR_SUCCESS)
      Message += QStringLiteral("; rollback failed with Win32 %1")
                     .arg(Fallback.State.RollbackErrorCode);
    return Message;
  }
  return Applied.Message;
}

QString SetPerformancePolicy(const QString &PolicyKey) {
  if (G_SetPerformancePolicy)
    return G_SetPerformancePolicy(PolicyKey);
  const int PolicyIndex = AegisNT::PerformancePolicyIndex(PolicyKey);
  const QString NormalizedKey = QString::fromLatin1(
      AegisNT::PerformancePolicyOptions[PolicyIndex].Key);
  if (PolicyKey != NormalizedKey)
    return AegisNT::TranslateText("Select an available performance policy.");

  const QString PreviousActiveKey = G_ActivePerformancePolicyKey;
  const QJsonObject PreviousSection =
      ConfigurationSection(AegisNT::PerformancePolicySection);
  const auto Applied = ApplyPerformancePolicy(NormalizedKey);
  if (!Applied.State.Applied)
    return Applied.Message;

  QJsonObject NextSection = PreviousSection;
  NextSection.insert(AegisNT::PerformancePolicyKey, NormalizedKey);
  Configuration.insert(AegisNT::PerformancePolicySection, NextSection);
  if (!SaveConfiguration()) {
    if (PreviousSection.isEmpty())
      Configuration.remove(AegisNT::PerformancePolicySection);
    else
      Configuration.insert(AegisNT::PerformancePolicySection, PreviousSection);
    const auto Restored = ApplyPerformancePolicy(PreviousActiveKey);
    QString Message = AegisNT::TranslateText(
        "The performance policy could not be saved to the configuration file.");
    if (!Restored.State.Applied)
      Message += QStringLiteral("; runtime rollback failed with Win32 %1")
                     .arg(Restored.State.ErrorCode);
    if (Restored.State.RollbackErrorCode != ERROR_SUCCESS)
      Message += QStringLiteral("; rollback failed with Win32 %1")
                     .arg(Restored.State.RollbackErrorCode);
    return Message;
  }
  if (!Applied.State.EcoQoSAvailable) {
#ifdef AEGIS_DLL_BUILD
    return AegisNT::TranslateText(
        "Host process scheduling was left unchanged; the operation task pool limit was updated.");
#else
    return AegisNT::TranslateText(
        "EcoQoS is unavailable; process priority and the operation task pool limit were updated.");
#endif
  }
  return Applied.Message;
}

bool SetPerformanceCpuCapacity(int Capacity, QString &Message) {
  Message.clear();
  if (Capacity != 0 &&
      (Capacity < 1 || Capacity > AegisNT::KPerformancePolicyMaxCpuCapacity)) {
    Message = AegisNT::TranslateText(
        "Select a logical processor budget between 1 and %1, or choose Automatic.")
                  .arg(AegisNT::KPerformancePolicyMaxCpuCapacity);
    return false;
  }

  const int PolicyIndex = AegisNT::PerformancePolicyIndex(
      ConfigurationValue("Performance", "Policy", "balanced").toString());
  const QString PolicyKey = QString::fromLatin1(
      AegisNT::PerformancePolicyOptions[PolicyIndex].Key);
  const int PreviousCapacity = std::clamp(ConfigurationValue(
      "Performance", AegisNT::PerformanceCpuCapacityKey, 0).toInt(), 0,
      AegisNT::KPerformancePolicyMaxCpuCapacity);
  const QJsonObject PreviousSection = ConfigurationSection("Performance");
  const QString PreviousActiveKey = G_ActivePerformancePolicyKey;
  const auto Applied = ApplyPerformancePolicy(PolicyKey, Capacity);
  if (!Applied.State.Applied) {
    Message = Applied.Message;
    return false;
  }

  QJsonObject UpdatedSection = PreviousSection;
  UpdatedSection.insert(AegisNT::PerformanceCpuCapacityKey, Capacity);
  Configuration.insert("Performance", UpdatedSection);
  if (!SaveConfiguration()) {
    if (PreviousSection.isEmpty())
      Configuration.remove("Performance");
    else
      Configuration.insert("Performance", PreviousSection);
    BumpConfigurationGeneration();
    const auto Restored = ApplyPerformancePolicy(PreviousActiveKey,
                                                 PreviousCapacity);
    Message = AegisNT::TranslateText(
        "The performance setting could not be saved; the previous value was restored.");
    if (!Restored.State.Applied)
      Message += QStringLiteral("; runtime rollback failed with Win32 %1")
                     .arg(Restored.State.ErrorCode);
    if (Restored.State.RollbackErrorCode != ERROR_SUCCESS)
      Message += QStringLiteral("; rollback failed with Win32 %1")
                     .arg(Restored.State.RollbackErrorCode);
    return false;
  }

  if (!Applied.State.EcoQoSAvailable) {
#ifdef AEGIS_DLL_BUILD
    Message = AegisNT::TranslateText(
        "Host process scheduling was left unchanged; the operation task pool limit was updated.");
#else
    Message = AegisNT::TranslateText(
        "EcoQoS is unavailable; process priority and the operation task pool limit were updated.");
#endif
  }
  return true;
}

QIcon CreateFluentIcon(Fluent::IconType Icon) { return Fluent::icon(Icon); }

void ShowLaunchAsDialog(QWidget *Parent);

FluentLabelBase *MakeLabel(const QString &Text, int PixelSize,
                           const QColor &Color, QFont::Weight Weight) {
  auto *Label = new FluentLabelBase(QString(), PixelSize, Weight);
  AegisNT::SetLocalizedText(Label, Text);
  QColor EffectiveColor = Color;
  if (Color == KTextPrimary) {
    Label->setProperty("TextRole", "Primary");
    EffectiveColor = PrimaryTextColor();
  } else if (Color == KTextMuted) {
    Label->setProperty("TextRole", "Muted");
    EffectiveColor = MutedTextColor();
  } else if (Color == KAccent) {
    Label->setProperty("TextRole", "Accent");
    EffectiveColor = CurrentThemePalette().Accent;
  }
  Label->setProperty("ThemeBasePixelSize", PixelSize);
  Label->setTextColor(EffectiveColor, EffectiveColor);
  Label->setProperty("ThemeAppliedTextColor", EffectiveColor);
  return Label;
}

IconWidget *MakeGlyph(Fluent::IconType Glyph, int IconSize) {
  const QIcon Image = Fluent::coloredIcon(Glyph, KAccent, KAccent);
  auto *Icon = new IconWidget(Image);
  Icon->setProperty("NlIcon", Image);
  Icon->setProperty("NlIconKind", static_cast<int>(Glyph));
  Icon->setFixedSize(IconSize, IconSize);
  return Icon;
}

QString ApplicationIconPath() {
  return AegisRuntimeDirPath() + "/Data/ICON.png";
}

int ColorDistanceSquared(QRgb Left, QRgb Right) {
  const int DeltaRed = qRed(Left) - qRed(Right);
  const int DeltaGreen = qGreen(Left) - qGreen(Right);
  const int DeltaBlue = qBlue(Left) - qBlue(Right);
  return DeltaRed * DeltaRed + DeltaGreen * DeltaGreen + DeltaBlue * DeltaBlue;
}

QRect ApplicationIconVisibleBounds(const QImage &Image) {
  if (Image.isNull())
    return {};

  const QRgb BackgroundSamples[] = {
      Image.pixel(0, 0),
      Image.pixel(std::max(0, Image.width() - 1), 0),
      Image.pixel(0, std::max(0, Image.height() - 1)),
      Image.pixel(std::max(0, Image.width() - 1),
                  std::max(0, Image.height() - 1)),
  };

  int SumAlpha = 0;
  int SumRed = 0;
  int SumGreen = 0;
  int SumBlue = 0;
  for (QRgb Sample : BackgroundSamples) {
    SumAlpha += qAlpha(Sample);
    SumRed += qRed(Sample);
    SumGreen += qGreen(Sample);
    SumBlue += qBlue(Sample);
  }

  const QRgb Background =
      qRgba(SumRed / 4, SumGreen / 4, SumBlue / 4, SumAlpha / 4);
  constexpr int HardAlphaThreshold = 72;
  constexpr int SoftAlphaThreshold = 12;
  constexpr int BackgroundToleranceSquared = 18 * 18 * 3;

  const auto IsVisiblePixel = [Background](QRgb Pixel) {
    const int Alpha = qAlpha(Pixel);
    if (Alpha <= SoftAlphaThreshold)
      return false;
    if (Alpha >= HardAlphaThreshold)
      return true;
    return ColorDistanceSquared(Pixel, Background) > BackgroundToleranceSquared;
  };

  int Left = Image.width();
  int Top = Image.height();
  int Right = -1;
  int Bottom = -1;
  for (int Y = 0; Y < Image.height(); ++Y) {
    const QRgb *Line = reinterpret_cast<const QRgb *>(Image.constScanLine(Y));
    for (int X = 0; X < Image.width(); ++X) {
      if (!IsVisiblePixel(Line[X]))
        continue;
      Left = std::min(Left, X);
      Top = std::min(Top, Y);
      Right = std::max(Right, X);
      Bottom = std::max(Bottom, Y);
    }
  }
  if (Right < Left || Bottom < Top)
    return QRect(0, 0, Image.width(), Image.height());
  return QRect(QPoint(Left, Top), QPoint(Right, Bottom));
}

QRect ApplicationIconFocusBounds(const QImage &Image,
                                 const QRect &VisibleBounds) {
  if (Image.isNull() || !VisibleBounds.isValid())
    return {};

  const int VisibleWidth = VisibleBounds.width();
  const int VisibleHeight = VisibleBounds.height();
  int Side = std::min(VisibleWidth, VisibleHeight);
  if (Side <= 0)
    return VisibleBounds;

  if (VisibleHeight > VisibleWidth * 1.08)
    Side = std::max(1, qRound(Side * 0.86));
  else if (VisibleWidth > VisibleHeight * 1.08)
    Side = std::max(1, qRound(Side * 0.9));

  const QPoint Center = VisibleBounds.center();
  int Left = Center.x() - Side / 2;
  int Top = Center.y() - Side / 2;

  Left = qBound(0, Left, std::max(0, Image.width() - Side));
  Top = qBound(0, Top, std::max(0, Image.height() - Side));
  return QRect(Left, Top, Side, Side);
}

// 图标文件运行期不变：读盘 + 全图逐像素扫描只做一次。
struct ApplicationIconCacheData {
  QImage Image;
  QRect VisibleBounds;
};

const ApplicationIconCacheData &ApplicationIconCache() {
  static const ApplicationIconCacheData Cached = [] {
    ApplicationIconCacheData Result;
    const QString Path = ApplicationIconPath();
    if (QFileInfo::exists(Path)) {
      Result.Image = QImage(Path);
      if (!Result.Image.isNull())
        Result.Image =
            Result.Image.convertToFormat(QImage::Format_ARGB32_Premultiplied);
      Result.VisibleBounds = ApplicationIconVisibleBounds(Result.Image);
    }
    return Result;
  }();
  return Cached;
}

QImage ApplicationIconImage() { return ApplicationIconCache().Image; }

QPixmap ApplicationIconPixmap(const QSize &TargetSize) {
  const QImage &Source = ApplicationIconCache().Image;
  if (Source.isNull() || TargetSize.width() <= 0 || TargetSize.height() <= 0)
    return {};

  const QRect Bounds = ApplicationIconCache().VisibleBounds;
  const QRect FocusBounds = ApplicationIconFocusBounds(Source, Bounds);
  QImage Cropped = Source.copy(FocusBounds.isValid() ? FocusBounds : Bounds);
  if (Cropped.isNull())
    return {};

  const QImage Scaled = Cropped.scaled(
      TargetSize, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
  if (Scaled.isNull())
    return {};

  const int Left = std::max(0, (Scaled.width() - TargetSize.width()) / 2);
  const int Top = std::max(0, (Scaled.height() - TargetSize.height()) / 2);
  return QPixmap::fromImage(
      Scaled.copy(Left, Top, TargetSize.width(), TargetSize.height()));
}

QPixmap ApplicationIconFitPixmap(const QSize &TargetSize) {
  const QImage &Source = ApplicationIconCache().Image;
  if (Source.isNull() || TargetSize.width() <= 0 || TargetSize.height() <= 0)
    return {};

  const QRect Bounds = ApplicationIconCache().VisibleBounds;
  QImage Cropped = Source.copy(
      Bounds.isValid() ? Bounds : QRect(0, 0, Source.width(), Source.height()));
  if (Cropped.isNull())
    return {};

  const QImage Scaled =
      Cropped.scaled(TargetSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  if (Scaled.isNull())
    return {};

  QImage Canvas(TargetSize, QImage::Format_ARGB32_Premultiplied);
  Canvas.fill(Qt::transparent);

  QPainter Painter(&Canvas);
  const int Left = std::max(0, (TargetSize.width() - Scaled.width()) / 2);
  const int Top = std::max(0, (TargetSize.height() - Scaled.height()) / 2);
  Painter.drawImage(QPoint(Left, Top), Scaled);
  Painter.end();

  return QPixmap::fromImage(Canvas);
}

QPixmap ApplicationIconPixmap(int Size) {
  return ApplicationIconPixmap(QSize(Size, Size));
}

QIcon ApplicationIcon() {
  QIcon Icon;
  for (const int Size : {16, 20, 24, 32, 40, 48, 64, 128, 256}) {
    const QPixmap Pixmap = ApplicationIconPixmap(Size);
    if (!Pixmap.isNull())
      Icon.addPixmap(Pixmap);
  }
  return Icon;
}

QWidget *MakeApplicationIconWidget(const QSize &IconSize) {
  const QPixmap Pixmap = ApplicationIconPixmap(IconSize);
  if (Pixmap.isNull())
    return MakeGlyph(Fluent::IconType::APPLICATION,
                     std::max(IconSize.width(), IconSize.height()));

  auto *Label = new BodyLabel;
  Label->setFixedSize(IconSize);
  Label->setAlignment(Qt::AlignCenter);
  Label->setScaledContents(true);
  Label->setPixmap(Pixmap);
  return Label;
}

QWidget *MakeApplicationIconWidget(int IconSize) {
  return MakeApplicationIconWidget(QSize(IconSize, IconSize));
}

QWidget *MakeApplicationIconFitWidget(const QSize &IconSize) {
  const QPixmap Pixmap = ApplicationIconFitPixmap(IconSize);
  if (Pixmap.isNull())
    return MakeGlyph(Fluent::IconType::APPLICATION,
                     std::max(IconSize.width(), IconSize.height()));

  auto *Label = new BodyLabel;
  Label->setFixedSize(IconSize);
  Label->setAlignment(Qt::AlignCenter);
  Label->setPixmap(Pixmap);
  return Label;
}

void InstallFluentScrollBar(QAbstractScrollArea *Area,
                            Qt::Orientation Orientation) {
  const char *Key = Orientation == Qt::Vertical ? "FluentScrollBarVertical"
                                               : "FluentScrollBarHorizontal";
  if (Area->property(Key).toBool())
    return;
  Area->setProperty(Key, true);
  QScrollBar *OriginalScrollBar = Orientation == Qt::Vertical
                                      ? Area->verticalScrollBar()
                                      : Area->horizontalScrollBar();
  auto *OverlayScrollBar = new ScrollBar(OriginalScrollBar, Area);
  OverlayScrollBar->setAnimationEnabled(true);
}

class InformationItem final : public LiquidGlassCard {
public:
  InformationItem(Fluent::IconType Glyph, const QString &Title,
                  const QString &Description, const QString &Value,
                  QWidget *Parent = nullptr)
      : LiquidGlassCard(Parent) {
    setObjectName("NlInformationItem");
    setProperty("NlIcon", Fluent::coloredIcon(Glyph, KAccent, KAccent));
    setProperty("NlIconKind", static_cast<int>(Glyph));
    setBorderRadius(8);
    setMinimumHeight(88);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Minimum);

    auto *Layout = new QHBoxLayout(this);
    Layout->setContentsMargins(16, 14, 16, 14);
    Layout->setSpacing(14);

    auto *IconHost = new QWidget;
    IconHost->setFixedSize(44, 44);
    const bool DarkMode =
        ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool();
    QColor IconBackground = ConfiguredColor("AccentColor", KAccent);
    IconBackground.setAlpha(DarkMode ? 52 : 28);
    IconHost->setStyleSheet(
        QString("background: rgba(%1,%2,%3,%4); border-radius: 22px;")
            .arg(IconBackground.red())
            .arg(IconBackground.green())
            .arg(IconBackground.blue())
            .arg(IconBackground.alpha()));
    auto *IconHostLayout = new QVBoxLayout(IconHost);
    IconHostLayout->setContentsMargins(0, 0, 0, 0);
    IconHostLayout->addWidget(MakeGlyph(Glyph, 22), 0, Qt::AlignCenter);
    Layout->addWidget(IconHost, 0, Qt::AlignTop);

    auto *TextLayout = new QVBoxLayout;
    TextLayout->setContentsMargins(0, 0, 0, 0);
    TextLayout->setSpacing(4);
    auto *TitleLabel = MakeLabel(Title, 14, KTextPrimary, QFont::DemiBold);
    auto *DescriptionLabel = MakeLabel(Description, 12, KTextMuted);
    TitleLabel->setObjectName("NlTitle");
    DescriptionLabel->setObjectName("NlDescription");
    DescriptionLabel->setWordWrap(true);
    TextLayout->addWidget(TitleLabel);
    TextLayout->addWidget(DescriptionLabel);
    Layout->addLayout(TextLayout, 1);

    ValueLabel = MakeLabel(Value, 14, KTextPrimary, QFont::Medium);
    ValueLabel->setObjectName("NlValue");
    ValueLabel->setAlignment(Qt::AlignRight | Qt::AlignTop);
    ValueLabel->setWordWrap(true);
    ValueLabel->setMinimumWidth(150);
    ValueLabel->setMaximumWidth(360);
    Layout->addWidget(ValueLabel);
  }

  void SetValue(const QString &Value) {
    AegisNT::SetLocalizedText(ValueLabel, Value);
  }

private:
  QLabel *ValueLabel = nullptr;
};

class InformationSectionHeader final : public QWidget {
public:
  InformationSectionHeader(const QString &Title, const QString &Description,
                           QWidget *Parent = nullptr)
      : QWidget(Parent) {
    auto *Layout = new QVBoxLayout(this);
    Layout->setContentsMargins(2, 8, 2, 2);
    Layout->setSpacing(6);

    Layout->addWidget(MakeLabel(Title, 17, KTextPrimary, QFont::DemiBold));
    if (!Description.trimmed().isEmpty()) {
      auto *DescriptionLabel = MakeLabel(Description, 12, KTextMuted);
      DescriptionLabel->setWordWrap(true);
      Layout->addWidget(DescriptionLabel);
    }

    auto *Divider = new QFrame;
    Divider->setFixedHeight(1);
    const bool DarkMode =
        ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool();
    const QColor DividerColor =
        DarkMode ? QColor(255, 255, 255, 24) : QColor(0, 0, 0, 18);
    Divider->setStyleSheet(
        QString("background: rgba(%1,%2,%3,%4); border: none;")
            .arg(DividerColor.red())
            .arg(DividerColor.green())
            .arg(DividerColor.blue())
            .arg(DividerColor.alpha()));
    Layout->addWidget(Divider);
  }
};

class InformationBadge final : public LiquidGlassCard {
public:
  InformationBadge(const QString &Caption, const QString &Value,
                   QWidget *Parent = nullptr)
      : LiquidGlassCard(Parent) {
    setBorderRadius(8);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto *Layout = new QVBoxLayout(this);
    Layout->setContentsMargins(14, 12, 14, 12);
    Layout->setSpacing(4);

    auto *CaptionLabel = MakeLabel(Caption, 11, KTextMuted, QFont::Medium);
    auto *ValueLabel = MakeLabel(Value, 14, KTextPrimary, QFont::DemiBold);
    ValueLabel->setWordWrap(true);
    Layout->addWidget(CaptionLabel);
    Layout->addWidget(ValueLabel);
  }
};

class InformationNoticeCard final : public LiquidGlassCard {
public:
  InformationNoticeCard(Fluent::IconType Glyph, const QString &Title,
                        const QString &Content, const QColor &Color,
                        QWidget *Parent = nullptr)
      : LiquidGlassCard(Parent) {
    setBorderRadius(8);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);

    auto *Layout = new QHBoxLayout(this);
    Layout->setContentsMargins(16, 14, 16, 14);
    Layout->setSpacing(12);

    auto *IconHost = new QWidget;
    IconHost->setFixedSize(40, 40);
    QColor Background = Color;
    Background.setAlpha(
        ConfigurationValue("Theme", "DarkMode", KDefaultThemeDarkMode).toBool()
            ? 54
            : 24);
    IconHost->setStyleSheet(
        QString("background: rgba(%1,%2,%3,%4); border-radius: 20px;")
            .arg(Background.red())
            .arg(Background.green())
            .arg(Background.blue())
            .arg(Background.alpha()));
    auto *IconHostLayout = new QVBoxLayout(IconHost);
    IconHostLayout->setContentsMargins(0, 0, 0, 0);
    IconHostLayout->addWidget(
        new IconWidget(Fluent::coloredIcon(Glyph, Color, Color)), 0,
        Qt::AlignCenter);
    Layout->addWidget(IconHost, 0, Qt::AlignTop);

    auto *TextLayout = new QVBoxLayout;
    TextLayout->setContentsMargins(0, 0, 0, 0);
    TextLayout->setSpacing(3);
    TextLayout->addWidget(MakeLabel(Title, 13, Color, QFont::DemiBold));
    auto *ContentLabel = MakeLabel(Content, 12, KTextMuted);
    ContentLabel->setWordWrap(true);
    TextLayout->addWidget(ContentLabel);
    Layout->addLayout(TextLayout, 1);
  }
};

QString QueryTestSigning() {
  using NtQuerySystemInformationFn =
      LONG(WINAPI *)(ULONG, PVOID, ULONG, PULONG);
  struct CodeIntegrityInformation {
    ULONG Length;
    ULONG Options;
  };
  CodeIntegrityInformation Information{sizeof(Information), 0};
  const HMODULE Ntdll = GetModuleHandleW(L"Ntdll.dll");
  if (!Ntdll)
    return "Unknown";
  const auto Query = reinterpret_cast<NtQuerySystemInformationFn>(
      GetProcAddress(Ntdll, "NtQuerySystemInformation"));
  if (!Query || Query(103, &Information, sizeof(Information), nullptr) != 0)
    return "Unknown";
  return (Information.Options & 0x2u) ? "Enabled" : "Disabled";
}

QString QueryNpcap() {
  SC_HANDLE Manager = OpenSCManagerW(nullptr, nullptr, SC_MANAGER_CONNECT);
  if (!Manager)
    return "Unknown";
  SC_HANDLE Service = OpenServiceW(Manager, L"npcap", SERVICE_QUERY_STATUS);
  if (!Service) {
    CloseServiceHandle(Manager);
    return "Not installed";
  }
  SERVICE_STATUS_PROCESS Status{};
  DWORD BytesNeeded = 0;
  const bool Ok = QueryServiceStatusEx(Service, SC_STATUS_PROCESS_INFO,
                                       reinterpret_cast<LPBYTE>(&Status),
                                       sizeof(Status), &BytesNeeded) != FALSE;
  CloseServiceHandle(Service);
  CloseServiceHandle(Manager);
  if (!Ok)
    return "Unknown";
  if (Status.dwCurrentState == SERVICE_RUNNING)
    return "Running";
  if (Status.dwCurrentState == SERVICE_STOPPED)
    return "Stopped";
  return "Installed";
}

QString CertificateState() {
  const QString Path = AegisRuntimeDirPath() + "/Data/CA_CERT.pem";
  return QFileInfo::exists(Path) ? "Certificate available"
                                 : "CA_CERT.pem not found";
}

QString FormatBytes(quint64 Bytes) {
  static const char *Units[] = {"B", "KB", "MB", "GB", "TB"};
  double Value = static_cast<double>(Bytes);
  int Index = 0;
  while (Value >= 1024.0 && Index < 4) {
    Value /= 1024.0;
    ++Index;
  }
  return QString::number(Value, Index == 0 ? 'f' : 'f', Index < 2 ? 0 : 1) +
         " " + Units[Index];
}

QString FormatRate(quint64 BytesPerSecond) {
  static const char *Units[] = {"B/s", "KiB/s", "MiB/s", "GiB/s", "TiB/s"};
  double Value = static_cast<double>(BytesPerSecond);
  int Unit = 0;
  while (Value >= 1024.0 && Unit < 4) {
    Value /= 1024.0;
    ++Unit;
  }
  return QString::number(Value, 'f', Unit == 0 ? 0 : 1) + " " + Units[Unit];
}

QString RegistryStringValue(HKEY RootKey, const wchar_t *SubKey,
                            const wchar_t *ValueName) {
  HKEY Key = nullptr;
  if (RegOpenKeyExW(RootKey, SubKey, 0, KEY_READ, &Key) != ERROR_SUCCESS)
    return {};

  DWORD Type = 0;
  DWORD Size = 0;
  const LONG QueryStatus =
      RegQueryValueExW(Key, ValueName, nullptr, &Type, nullptr, &Size);
  if (QueryStatus != ERROR_SUCCESS ||
      (Type != REG_SZ && Type != REG_EXPAND_SZ && Type != REG_MULTI_SZ) ||
      Size == 0) {
    RegCloseKey(Key);
    return {};
  }

  std::wstring Buffer(static_cast<size_t>(Size / sizeof(wchar_t)) + 1, L'\0');
  if (RegQueryValueExW(Key, ValueName, nullptr, &Type,
                       reinterpret_cast<LPBYTE>(Buffer.data()),
                       &Size) != ERROR_SUCCESS) {
    RegCloseKey(Key);
    return {};
  }
  RegCloseKey(Key);
  while (!Buffer.empty() && Buffer.back() == L'\0')
    Buffer.pop_back();
  return QString::fromWCharArray(Buffer.c_str()).trimmed();
}

DWORD RegistryDwordValue(HKEY RootKey, const wchar_t *SubKey,
                         const wchar_t *ValueName, DWORD Fallback = 0) {
  HKEY Key = nullptr;
  if (RegOpenKeyExW(RootKey, SubKey, 0, KEY_READ, &Key) != ERROR_SUCCESS)
    return Fallback;
  DWORD Type = 0;
  DWORD Value = Fallback;
  DWORD Size = sizeof(Value);
  if (RegQueryValueExW(Key, ValueName, nullptr, &Type,
                       reinterpret_cast<LPBYTE>(&Value),
                       &Size) != ERROR_SUCCESS ||
      Type != REG_DWORD) {
    RegCloseKey(Key);
    return Fallback;
  }
  RegCloseKey(Key);
  return Value;
}

QString QueryWindowsVersionText() {
  const QString ProductName = RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
      L"ProductName");
  const QString DisplayVersion = RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
      L"DisplayVersion");
  const QString CurrentBuild = RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
      L"CurrentBuild");
  const DWORD Ubr = RegistryDwordValue(
      HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
      L"UBR", 0);

  QString Version =
      ProductName.isEmpty() ? QSysInfo::prettyProductName() : ProductName;
  if (!DisplayVersion.isEmpty())
    Version += " " + DisplayVersion;
  if (!CurrentBuild.isEmpty())
    Version += QString(" (build %1.%2)").arg(CurrentBuild).arg(Ubr);
  return Version;
}

QString QueryCpuName() {
  return RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0",
      L"ProcessorNameString");
}

QString QuerySystemManufacturer() {
  return RegistryStringValue(HKEY_LOCAL_MACHINE,
                             L"HARDWARE\\DESCRIPTION\\System\\BIOS",
                             L"SystemManufacturer");
}

QString QuerySystemModel() {
  return RegistryStringValue(HKEY_LOCAL_MACHINE,
                             L"HARDWARE\\DESCRIPTION\\System\\BIOS",
                             L"SystemProductName");
}

QString QueryBoardName() {
  const QString Manufacturer = RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS",
      L"BaseBoardManufacturer");
  const QString Product = RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS",
      L"BaseBoardProduct");
  return (Manufacturer + " " + Product).trimmed();
}

QString QueryBiosName() {
  const QString Vendor = RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS",
      L"BIOSVendor");
  const QString Version = RegistryStringValue(
      HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\BIOS",
      L"BIOSVersion");
  return (Vendor + " " + Version).trimmed();
}

QString QueryGraphicsAdapters() {
  QStringList Adapters;
  DISPLAY_DEVICEW Device{};
  Device.cb = sizeof(Device);
  for (DWORD Index = 0;
       EnumDisplayDevicesW(nullptr, Index, &Device, 0) != FALSE; ++Index) {
    if ((Device.StateFlags & DISPLAY_DEVICE_ACTIVE) == 0 ||
        (Device.StateFlags & DISPLAY_DEVICE_MIRRORING_DRIVER) != 0) {
      Device = DISPLAY_DEVICEW{};
      Device.cb = sizeof(Device);
      continue;
    }
    const QString Name = QString::fromWCharArray(Device.DeviceString).trimmed();
    if (!Name.isEmpty() && !Adapters.contains(Name))
      Adapters.append(Name);
    Device = DISPLAY_DEVICEW{};
    Device.cb = sizeof(Device);
  }
  return Adapters.isEmpty() ? "Unknown" : Adapters.join(" | ");
}

QString QueryMemoryInstalled() {
  MEMORYSTATUSEX Memory{};
  Memory.dwLength = sizeof(Memory);
  if (!GlobalMemoryStatusEx(&Memory))
    return "Unknown";
  return FormatBytes(static_cast<quint64>(Memory.ullTotalPhys));
}

QString QueryWindowsVolumePath() {
  std::vector<wchar_t> Directory(32768);
  const UINT Length = GetWindowsDirectoryW(Directory.data(),
                                           static_cast<UINT>(Directory.size()));
  return Length > 0 && Length < Directory.size()
             ? QString::fromWCharArray(Directory.data(), static_cast<int>(Length))
             : QString();
}

QString QuerySystemDriveSummary() {
  const QString WindowsDirectory = QueryWindowsVolumePath();
  if (WindowsDirectory.isEmpty())
    return "Unknown";
  const QStorageInfo Storage(WindowsDirectory);
  if (!Storage.isValid() || !Storage.isReady() || Storage.bytesTotal() <= 0 ||
      Storage.bytesFree() < 0 || Storage.bytesFree() > Storage.bytesTotal())
    return "Unknown";
  const quint64 Total = static_cast<quint64>(Storage.bytesTotal());
  const quint64 Free = static_cast<quint64>(Storage.bytesFree());
  const quint64 Used = Total > Free ? Total - Free : 0;
  return QString("%1  |  %2 used")
      .arg(QDir::toNativeSeparators(Storage.rootPath()), FormatBytes(Used));
}

QString FormatDuration(quint64 Milliseconds) {
  quint64 Seconds = Milliseconds / 1000;
  const quint64 Days = Seconds / 86400;
  Seconds %= 86400;
  const quint64 Hours = Seconds / 3600;
  Seconds %= 3600;
  const quint64 Minutes = Seconds / 60;
  Seconds %= 60;

  QStringList Parts;
  if (Days > 0)
    Parts.append(QString::number(Days) + "d");
  if (Hours > 0 || !Parts.isEmpty())
    Parts.append(QString::number(Hours) + "h");
  if (Minutes > 0 || !Parts.isEmpty())
    Parts.append(QString::number(Minutes) + "m");
  Parts.append(QString::number(Seconds) + "s");
  return Parts.join(' ');
}

struct NetworkTrafficSnapshot {
  struct InterfaceCounters {
    quint64 InBytes = 0;
    quint64 OutBytes = 0;
  };
  quint64 InBytes = 0;
  quint64 OutBytes = 0;
  bool Available = false;
  bool PhysicalOnly = false;
  QHash<quint64, InterfaceCounters> Interfaces;
};

NetworkTrafficSnapshot QueryNetworkTrafficSnapshot() {
  NetworkTrafficSnapshot Snapshot;
  PMIB_IF_TABLE2 Table = nullptr;
  if (GetIfTable2(&Table) != NO_ERROR || !Table)
    return Snapshot;
  const std::unique_ptr<MIB_IF_TABLE2, decltype(&FreeMibTable)> TableOwner(
      Table, &FreeMibTable);

  const auto Eligible = [](const MIB_IF_ROW2 &Row) {
    return !Row.InterfaceAndOperStatusFlags.FilterInterface &&
           Row.Type != IF_TYPE_SOFTWARE_LOOPBACK &&
           Row.OperStatus == IfOperStatusUp &&
           Row.MediaConnectState == MediaConnectStateConnected;
  };
  for (ULONG Index = 0; Index < Table->NumEntries; ++Index) {
    const MIB_IF_ROW2 &Row = Table->Table[Index];
    if (Eligible(Row) && Row.InterfaceAndOperStatusFlags.HardwareInterface) {
      Snapshot.PhysicalOnly = true;
      break;
    }
  }
  for (ULONG Index = 0; Index < Table->NumEntries; ++Index) {
    const MIB_IF_ROW2 &Row = Table->Table[Index];
    if (!Eligible(Row) ||
        (Snapshot.PhysicalOnly && !Row.InterfaceAndOperStatusFlags.HardwareInterface))
      continue;
    Snapshot.InBytes += Row.InOctets;
    Snapshot.OutBytes += Row.OutOctets;
    Snapshot.Interfaces.insert(Row.InterfaceLuid.Value, {Row.InOctets, Row.OutOctets});
  }
  Snapshot.Available = true;
  return Snapshot;
}

struct NetworkTrafficRateSample {
  bool Available = false;
  quint64 ReceiveRate = 0;
  quint64 SendRate = 0;
  qint64 IntervalMs = 0;
};

class NetworkTrafficRateSampler {
public:
  NetworkTrafficRateSample Sample(const NetworkTrafficSnapshot &Current,
                                  qint64 SampleTimeMs) {
    NetworkTrafficRateSample Result;
    if (!Current.Available || SampleTimeMs <= 0) {
      Reset();
      return Result;
    }

    const qint64 ElapsedMs = PreviousSampleTime > 0
                                ? SampleTimeMs - PreviousSampleTime : 0;
    bool Valid = PreviousNetwork.Available && ElapsedMs > 0 &&
                 Current.PhysicalOnly == PreviousNetwork.PhysicalOnly &&
                 Current.Interfaces.size() == PreviousNetwork.Interfaces.size();
    long double ReceivedBytes = 0, SentBytes = 0;
    if (Valid) {
      for (auto Entry = Current.Interfaces.cbegin();
           Entry != Current.Interfaces.cend(); ++Entry) {
        const auto Previous = PreviousNetwork.Interfaces.constFind(Entry.key());
        if (Previous == PreviousNetwork.Interfaces.cend() ||
            Entry->InBytes < Previous->InBytes ||
            Entry->OutBytes < Previous->OutBytes) {
          Valid = false;
          break;
        }
        ReceivedBytes += Entry->InBytes - Previous->InBytes;
        SentBytes += Entry->OutBytes - Previous->OutBytes;
      }
    }
    // 差分只在相同网卡集合且计数器未回退时成立，避免热插拔、VPN
    // 切换或计数器重置把累计字节伪装成瞬时流量。
    if (Valid) {
      const auto ToRate = [ElapsedMs](long double Bytes) -> quint64 {
        const long double Value = Bytes * 1000.0L / ElapsedMs;
        const auto Maximum = std::numeric_limits<quint64>::max();
        return Value >= static_cast<long double>(Maximum)
                   ? Maximum : static_cast<quint64>(Value);
      };
      Result.Available = true;
      Result.ReceiveRate = ToRate(ReceivedBytes);
      Result.SendRate = ToRate(SentBytes);
      Result.IntervalMs = ElapsedMs;
    }
    PreviousNetwork = Current;
    PreviousSampleTime = SampleTimeMs;
    return Result;
  }

  void Reset() {
    PreviousNetwork = {};
    PreviousSampleTime = 0;
  }

private:
  NetworkTrafficSnapshot PreviousNetwork;
  qint64 PreviousSampleTime = 0;
};

struct PaintThemeSnapshot {
  bool DarkMode = false;
  QColor Accent;
};

// paintEvent 每帧查询主题配置的缓存：仅在配置代数变化时重读。
// 只在 GUI 线程调用，静态缓存无需加锁。
PaintThemeSnapshot QueryPaintTheme() {
  static PaintThemeSnapshot Cached;
  static int CachedGeneration = -1;
  const int Generation = CurrentConfigurationGeneration();
  if (Generation != CachedGeneration) {
    Cached.DarkMode = ConfigurationValue("Theme", "DarkMode",
                                         KDefaultThemeDarkMode).toBool();
    Cached.Accent = ConfiguredColor("AccentColor", KAccent);
    CachedGeneration = Generation;
  }
  return Cached;
}

class CircularGaugeWidget final : public QWidget {
public:
  explicit CircularGaugeWidget(QWidget *Parent = nullptr) : QWidget(Parent) {
    setObjectName("NlCircularGauge");
    setFixedSize(118, 118);
    setProperty("NlGaugeMode", "percent");
    setProperty("NlGaugeAvailable", false);
    setProperty("NlGaugePercent", -1);
    setProperty("NlGaugeValue", QString::fromUtf8("—"));
    setProperty("NlGaugeHistoryUnit", "%");
  }

  void SetValue(int Value, const QString &Text, qint64 SampleTime = 0) {
    if (RateMode)
      ClearHistory();
    RateMode = false;
    Available = Value >= 0;
    Percent = Available ? std::clamp(Value, 0, 100) : -1;
    CenterTextSource = Text;
    CenterText = AegisNT::TranslateText(Text);
    ValueText = Available ? QString::number(Percent) + "%" : QString::fromUtf8("—");
    SecondaryValueText.clear();
    PublishState("percent", "%");
    setProperty("NlGaugeReceiveRate", QVariant());
    setProperty("NlGaugeSendRate", QVariant());
    RecordSample(Percent, -1, SampleTime);
    update();
  }

  void SetRate(bool Valid, quint64 Receive, quint64 Send, const QString &Text,
               qint64 SampleTime, qint64 IntervalMs) {
    if (!RateMode)
      ClearHistory();
    RateMode = true;
    Available = Valid;
    Percent = -1;
    CenterTextSource = Text;
    CenterText = AegisNT::TranslateText(Text);
    ValueText = Valid ? FormatRate(Receive) : QString::fromUtf8("—");
    SecondaryValueText = Valid ? FormatRate(Send) : QString::fromUtf8("—");
    PublishState("rate", "B/s");
    setProperty("NlGaugeReceiveRate", Valid ? QVariant::fromValue<qulonglong>(Receive) : QVariant());
    setProperty("NlGaugeSendRate", Valid ? QVariant::fromValue<qulonglong>(Send) : QVariant());
    RecordSample(Valid ? static_cast<double>(Receive) : -1,
                 Valid ? static_cast<double>(Send) : -1, SampleTime);
    setProperty("NlGaugeSampleIntervalMs", std::max<qint64>(0, IntervalMs));
    update();
  }

protected:
  void changeEvent(QEvent *Event) override {
    if (Event->type() == QEvent::LanguageChange) {
      CenterText = AegisNT::TranslateText(CenterTextSource);
      setProperty("NlGaugeText", CenterText);
      update();
    }
    QWidget::changeEvent(Event);
  }

  void paintEvent(QPaintEvent *Event) override {
    Q_UNUSED(Event);
    QPainter Painter(this);
    Painter.setRenderHint(QPainter::Antialiasing, true);
    const PaintThemeSnapshot Theme = QueryPaintTheme();

    if (RateMode) {
      // Throughput has no percentage denominator. Display the measured rates
      // and a linear, explicitly labelled history scale instead of a ring.
      QFont RateFont = font();
      RateFont.setPixelSize(12);
      RateFont.setWeight(QFont::DemiBold);
      Painter.setFont(RateFont);
      Painter.setPen(Theme.Accent);
      Painter.drawText(QRectF(3, 3, width() - 6, 22), Qt::AlignLeft | Qt::AlignVCenter,
                       QString::fromUtf8("↓ ") + ValueText);
      Painter.setPen(MutedTextColor());
      Painter.drawText(QRectF(3, 26, width() - 6, 22), Qt::AlignLeft | Qt::AlignVCenter,
                       QString::fromUtf8("↑ ") + SecondaryValueText);
      const QRectF Plot(3, 56, width() - 6, 37);
      double Ceiling = 1;
      for (const auto &Value : History) Ceiling = std::max(Ceiling, Value.toDouble());
      for (const auto &Value : SecondaryHistory) Ceiling = std::max(Ceiling, Value.toDouble());
      Painter.setPen(QColor(130, 145, 165, Theme.DarkMode ? 70 : 100));
      Painter.drawLine(Plot.bottomLeft(), Plot.bottomRight());
      const auto DrawSeries = [&](const QVariantList &Values, const QColor &Color) {
        if (Values.size() < 2) return;
        QPainterPath Path;
        bool Connected = false;
        const qint64 FirstTime = SampleTimes.first().toLongLong();
        const qint64 TimeSpan = SampleTimes.last().toLongLong() - FirstTime;
        for (int I = 0; I < Values.size(); ++I) {
          const double Value = Values[I].toDouble();
          if (Value < 0) { Connected = false; continue; }
          const double Position = TimeSpan > 0
              ? static_cast<double>(SampleTimes[I].toLongLong() - FirstTime) / TimeSpan
              : static_cast<double>(I) / (Values.size() - 1);
          const QPointF Point(Plot.left() + Position * Plot.width(),
                              Plot.bottom() - Plot.height() * Value / Ceiling);
          if (Connected) Path.lineTo(Point); else Path.moveTo(Point);
          Connected = true;
        }
        Painter.setPen(QPen(Color, 1.5));
        Painter.drawPath(Path);
      };
      DrawSeries(History, Theme.Accent);
      DrawSeries(SecondaryHistory, MutedTextColor());
      QFont AxisFont = font(); AxisFont.setPixelSize(9);
      Painter.setFont(AxisFont); Painter.setPen(MutedTextColor());
      const quint64 AxisMaximum = Ceiling >= static_cast<double>(std::numeric_limits<quint64>::max())
          ? std::numeric_limits<quint64>::max()
          : static_cast<quint64>(std::ceil(Ceiling));
      Painter.drawText(QRectF(3, 97, width() - 6, 18), Qt::AlignLeft | Qt::AlignVCenter,
                       "0 – " + FormatRate(AxisMaximum));
      return;
    }

    const QRectF RingRect(12.0, 12.0, width() - 24.0, height() - 24.0);
    QPen TrackPen(QColor(160, 160, 160, Theme.DarkMode ? 48 : 36), 10.0,
                  Qt::SolidLine, Qt::RoundCap);
    Painter.setPen(TrackPen);
    Painter.drawArc(RingRect, 225 * 16, -270 * 16);

    QColor Accent = Theme.Accent;
    if (Percent >= 85)
      Accent = QColor("#D13438");
    else if (Percent >= 65)
      Accent = QColor("#F0A10A");

    QPen ValuePen(Accent, 10.0, Qt::SolidLine, Qt::RoundCap);
    Painter.setPen(ValuePen);
    if (Available)
      Painter.drawArc(RingRect, 225 * 16, -qRound(270.0 * Percent / 100.0) * 16);

    Painter.setPen(PrimaryTextColor());
    QFont PercentFont = font();
    PercentFont.setPixelSize(24);
    PercentFont.setWeight(QFont::DemiBold);
    Painter.setFont(PercentFont);
    Painter.drawText(rect().adjusted(0, 8, 0, -8), Qt::AlignCenter,
                     ValueText);

    Painter.setPen(MutedTextColor());
    QFont CaptionFont = font();
    CaptionFont.setPixelSize(10);
    Painter.setFont(CaptionFont);
    Painter.drawText(rect().adjusted(12, 68, -12, -8),
                     Qt::AlignHCenter | Qt::TextWordWrap, CenterText);
  }

private:
  void ClearHistory() {
    History.clear();
    SecondaryHistory.clear();
    SampleTimes.clear();
  }

  void PublishState(const char *Mode, const char *Unit) {
    setProperty("NlGaugeMode", Mode);
    setProperty("NlGaugeAvailable", Available);
    setProperty("NlGaugePercent", Percent);
    setProperty("NlGaugeValue", ValueText);
    setProperty("NlGaugeSecondaryValue", SecondaryValueText);
    setProperty("NlGaugeText", CenterText);
    setProperty("NlGaugeHistoryUnit", Unit);
  }

  void RecordSample(double Value, double Secondary, qint64 SampleTime) {
    if (SampleTime <= 0) SampleTime = static_cast<qint64>(GetTickCount64());
    const qint64 Previous = SampleTimes.isEmpty() ? 0 : SampleTimes.last().toLongLong();
    History.append(Value);
    SecondaryHistory.append(Secondary);
    SampleTimes.append(SampleTime);
    while (History.size() > 60) {
      History.removeFirst(); SecondaryHistory.removeFirst(); SampleTimes.removeFirst();
    }
    setProperty("NlGaugeHistory", History);
    setProperty("NlGaugeSecondaryHistory", SecondaryHistory);
    setProperty("NlGaugeHistoryTimes", SampleTimes);
    setProperty("NlGaugeSampleTimeMs", SampleTime);
    setProperty("NlGaugeSampleIntervalMs", Previous ? std::max<qint64>(0, SampleTime - Previous) : 0);
  }

  bool RateMode = false, Available = false;
  int Percent = -1;
  QString CenterTextSource;
  QString CenterText;
  QString ValueText = QString::fromUtf8("—"), SecondaryValueText;
  QVariantList History, SecondaryHistory, SampleTimes;
};

class PerformanceDashboardCard final : public LiquidGlassCard {
public:
  PerformanceDashboardCard(Fluent::IconType Glyph, const QString &Title,
                           const QString &Description,
                           QWidget *Parent = nullptr)
      : LiquidGlassCard(Parent) {
    setObjectName("NlPerformanceCard");
    setProperty("NlIcon", Fluent::coloredIcon(Glyph, KAccent, KAccent));
    setProperty("NlIconKind", static_cast<int>(Glyph));
    setProperty("NlDashboardExpanded", true);
    setBorderRadius(8);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

    auto *Layout = new QVBoxLayout(this);
    Layout->setContentsMargins(18, 16, 18, 16);
    Layout->setSpacing(12);

    auto *Header = new QHBoxLayout;
    Header->setContentsMargins(0, 0, 0, 0);
    Header->setSpacing(12);
    Header->addWidget(MakeGlyph(Glyph, 22), 0, Qt::AlignTop);

    auto *TitleLayout = new QVBoxLayout;
    TitleLayout->setContentsMargins(0, 0, 0, 0);
    TitleLayout->setSpacing(2);
    auto *TitleLabel = MakeLabel(Title, 14, KTextPrimary, QFont::DemiBold);
    TitleLabel->setObjectName("NlDashboardTitle");
    TitleLayout->addWidget(TitleLabel);
    auto *DescriptionLabel = MakeLabel(Description, 11, KTextMuted);
    DescriptionLabel->setObjectName("NlDashboardDescription");
    DescriptionLabel->setWordWrap(true);
    TitleLayout->addWidget(DescriptionLabel);
    Header->addLayout(TitleLayout, 1);

    SummaryLabel = MakeLabel("Unknown", 16, KAccent, QFont::DemiBold);
    SummaryLabel->setObjectName("NlDashboardSummary");
    SummaryLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    SummaryLabel->setMinimumWidth(96);
    Header->addWidget(SummaryLabel);

    ToggleButton = new PushButton;
    ToggleButton->setObjectName("NlDashboardToggle");
    AegisNT::SetLocalizedText(ToggleButton, "Collapse");
    ToggleButton->setCursor(Qt::PointingHandCursor);
    ToggleButton->setMinimumHeight(30);
    ToggleButton->setMinimumWidth(88);
    Header->addWidget(ToggleButton);
    Layout->addLayout(Header);

    Body = new QWidget;
    auto *BodyLayout = new QHBoxLayout(Body);
    BodyLayout->setContentsMargins(0, 0, 0, 0);
    BodyLayout->setSpacing(18);

    Gauge = new CircularGaugeWidget;
    BodyLayout->addWidget(Gauge, 0, Qt::AlignTop);

    auto *DetailLayout = new QVBoxLayout;
    DetailLayout->setContentsMargins(0, 2, 0, 0);
    DetailLayout->setSpacing(8);
    DetailPrimary = MakeLabel("-", 12, KTextPrimary, QFont::Medium);
    DetailSecondary = MakeLabel("-", 11, KTextMuted);
    DetailTertiary = MakeLabel("-", 11, KTextMuted);
    DetailPrimary->setObjectName("NlDashboardPrimary");
    DetailSecondary->setObjectName("NlDashboardSecondary");
    DetailTertiary->setObjectName("NlDashboardTertiary");
    DetailPrimary->setWordWrap(true);
    DetailSecondary->setWordWrap(true);
    DetailTertiary->setWordWrap(true);
    DetailLayout->addWidget(DetailPrimary);
    DetailLayout->addWidget(DetailSecondary);
    DetailLayout->addWidget(DetailTertiary);
    DetailLayout->addStretch();
    BodyLayout->addLayout(DetailLayout, 1);
    Layout->addWidget(Body);

    QObject::connect(ToggleButton, &QPushButton::clicked, this, [this] {
      if (ToggleHandler)
        ToggleHandler(!Expanded);
      else
        SetExpanded(!Expanded);
    });
  }

  void SetExpanded(bool Value) {
    Expanded = Value;
    setProperty("NlDashboardExpanded", Expanded);
    Body->setVisible(Expanded);
    AegisNT::SetLocalizedText(ToggleButton, Expanded ? "Collapse" : "Expand");
  }

  bool IsExpanded() const { return Expanded; }

  void SetToggleHandler(std::function<void(bool)> Handler) {
    ToggleHandler = std::move(Handler);
  }

  void UpdateDashboard(int Percent, const QString &Summary,
                       const QString &Primary, const QString &Secondary,
                       const QString &Tertiary,
                       const QString &GaugeCaption = {}, qint64 SampleTime = 0) {
    AegisNT::SetLocalizedText(SummaryLabel, Summary);
    Gauge->SetValue(Percent, GaugeCaption.isEmpty() ? Summary : GaugeCaption, SampleTime);
    AegisNT::SetLocalizedText(DetailPrimary, Primary);
    AegisNT::SetLocalizedText(DetailSecondary, Secondary);
    AegisNT::SetLocalizedText(DetailTertiary, Tertiary);
  }

  void UpdateRateDashboard(bool Available, quint64 ReceiveRate, quint64 SendRate,
                           const QString &Summary, const QString &Primary,
                           const QString &Secondary, const QString &Tertiary,
                           qint64 SampleTime = 0, qint64 IntervalMs = 0) {
    AegisNT::SetLocalizedText(SummaryLabel, Summary);
    Gauge->SetRate(Available, ReceiveRate, SendRate, "Receive / transmit", SampleTime, IntervalMs);
    AegisNT::SetLocalizedText(DetailPrimary, Primary);
    AegisNT::SetLocalizedText(DetailSecondary, Secondary);
    AegisNT::SetLocalizedText(DetailTertiary, Tertiary);
  }

private:
  bool Expanded = true;
  QWidget *Body = nullptr;
  PushButton *ToggleButton = nullptr;
  CircularGaugeWidget *Gauge = nullptr;
  FluentLabelBase *SummaryLabel = nullptr;
  FluentLabelBase *DetailPrimary = nullptr;
  FluentLabelBase *DetailSecondary = nullptr;
  FluentLabelBase *DetailTertiary = nullptr;
  std::function<void(bool)> ToggleHandler;
};

TableWidget *MakeTable(const QStringList &Headers) {
  auto *Table = new TableWidget;
  AegisNT::InstallTableTranslation(Table);
  InstallFluentScrollBar(Table, Qt::Vertical);
  InstallFluentScrollBar(Table, Qt::Horizontal);
  Table->setColumnCount(Headers.size());
  Table->setRowCount(0);
  Table->setHorizontalHeaderLabels(Headers);
  Table->horizontalHeader()->setStretchLastSection(true);
  Table->horizontalHeader()->setMinimumSectionSize(80);
  Table->horizontalHeader()->setFixedHeight(34);
  Table->verticalHeader()->hide();
  Table->verticalHeader()->setDefaultSectionSize(KCompactTableRowHeight);
  Table->setAlternatingRowColors(false);
  Table->setSelectionBehavior(QAbstractItemView::SelectRows);
  Table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  Table->setShowGrid(false);
  Table->setWordWrap(false);
  Table->setTextElideMode(Qt::ElideRight);
  Table->setProperty("UseGenericDetailDialog", true);
  QObject::connect(
      Table, &QTableWidget::cellDoubleClicked, Table, [Table](int Row, int) {
        if (!Table->property("UseGenericDetailDialog").toBool() || Row < 0 ||
            Row >= Table->rowCount())
          return;

        QStringList Lines;
        for (int Column = 0; Column < Table->columnCount(); ++Column) {
          const QString Header =
              Table->horizontalHeaderItem(Column)
                  ? Table->horizontalHeaderItem(Column)->text()
                  : QString("Column %1").arg(Column + 1);
          const QTableWidgetItem *Item = Table->item(Row, Column);
          const QString Value = Item ? AegisNT::DisplayTableText(Table->model()->index(Row, Column)) : QString();
          Lines.append(QString("%1: %2").arg(Header, Value.isEmpty() ? "(empty)"
                                                                     : Value));
        }

        auto *Dialog = new QDialog(Table->window());
        Dialog->setAttribute(Qt::WA_DeleteOnClose);
        Dialog->resize(900, 610);
        Dialog->setWindowTitle(
            Table->property("DetailDialogTitle").toString().isEmpty()
                ? QString("Details")
                : Table->property("DetailDialogTitle").toString());
        auto *Layout = new QVBoxLayout(Dialog);
        Layout->setContentsMargins(14, 14, 14, 14);
        Layout->setSpacing(8);
        auto *Text = new PlainTextEdit;
        Text->setReadOnly(true);
        Text->setFont(QFont("Cascadia Mono", 10));
        Text->setPlainText(Lines.join("\n\n"));
        InstallFluentScrollBar(Text, Qt::Vertical);
        auto *Close = MakeButton("Close", true);
        Layout->addWidget(Text, 1);
        Layout->addWidget(Close, 0, Qt::AlignRight);
        QObject::connect(Close, &QPushButton::clicked, Dialog,
                         &QDialog::accept);
        ApplyDialogTheme(Dialog);
        Dialog->show();
      });
  return Table;
}

void ConfigureToolbarLayout(QHBoxLayout *Layout, int Spacing) {
  if (!Layout)
    return;
  Layout->setContentsMargins(0, 0, 0, 0);
  Layout->setSpacing(Spacing);
}

void ConfigurePageLayout(QVBoxLayout *Layout,
                         int Spacing = KCompactPageSpacing) {
  if (!Layout)
    return;
  Layout->setContentsMargins(0, 0, 0, 0);
  Layout->setSpacing(Spacing);
}

LiquidGlassFrame *AddSettingRow(QVBoxLayout *Layout, const QString &Title,
                                const QString &Description, QWidget *Control) {
  auto *Row = new LiquidGlassFrame;
  Row->EnableHighlight();
  Row->setObjectName("settingRow");
  Row->setMinimumHeight(64);
  auto *RowLayout = new QHBoxLayout(Row);
  RowLayout->setContentsMargins(16, 8, 16, 8);
  auto *TextLayout = new QVBoxLayout;
  TextLayout->setSpacing(2);
  TextLayout->addWidget(MakeLabel(Title, 12, KTextPrimary, QFont::DemiBold));
  auto *Caption = MakeLabel(Description, 10, KTextMuted);
  Caption->setWordWrap(true);
  TextLayout->addWidget(Caption);
  RowLayout->addLayout(TextLayout, 1);
  RowLayout->addWidget(Control);
  Layout->addWidget(Row);
  return Row;
}

void ConfigureSearchLineEdit(SearchLineEdit *Edit, const QString &Placeholder,
                             int MaximumWidth) {
  if (!Edit)
    return;
  Edit->setPlaceholderText(Placeholder);
  Edit->setClearButtonEnabled(true);
  Edit->setMaximumWidth(MaximumWidth > 0 ? MaximumWidth : KStandardSearchWidth);
}

void ConfigureLineEdit(LineEdit *Edit, const QString &Placeholder,
                       int MaximumWidth) {
  if (!Edit)
    return;
  Edit->setPlaceholderText(Placeholder);
  if (MaximumWidth > 0)
    Edit->setMaximumWidth(MaximumWidth);
}

PushButton *MakeButton(const QString &Text, bool Primary) {
  PushButton *Button =
      Primary ? static_cast<PushButton *>(new PrimaryPushButton(Text))
              : new PushButton(Text);
  Button->setCursor(Qt::PointingHandCursor);
  Button->setMinimumHeight(34);
  return Button;
}

void ConfigureActionButton(PushButton *Button, int Width, int Height) {
  if (!Button)
    return;
  Button->setMinimumWidth(Width);
  Button->setMaximumWidth(Width);
  Button->setFixedHeight(Height);
}

void SetTableRefreshEnabled(QTableWidget *Table, bool Enabled,
                            bool SortingEnabled) {
  if (!Table)
    return;
  if (!Enabled) {
    Table->setSortingEnabled(false);
    Table->setUpdatesEnabled(false);
    return;
  }
  Table->setUpdatesEnabled(true);
  Table->setSortingEnabled(SortingEnabled);
}

void SetRefreshUiState(PushButton *Button, IndeterminateProgressRing *Indicator,
                       BodyLabel *StatusLabel, bool Refreshing,
                       const QString &IdleText, const QString &RefreshingText,
                       const QString &IdleStatus,
                       const QString &RefreshingStatus) {
  if (Button) {
    Button->setEnabled(!Refreshing);
    Button->setText(Refreshing ? RefreshingText : IdleText);
  }
  if (Indicator) {
    if (Refreshing) {
      Indicator->show();
      Indicator->start();
    } else {
      Indicator->stop();
      Indicator->hide();
    }
  }
  if (StatusLabel) {
    if (Refreshing && !RefreshingStatus.isEmpty())
      StatusLabel->setText(RefreshingStatus);
    else if (!Refreshing && !IdleStatus.isEmpty())
      StatusLabel->setText(IdleStatus);
  }
}

void ConnectMenuAction(QAction *Action, QObject *Context,
                       std::function<void()> Handler) {
  QObject::connect(
      Action, &QAction::triggered, Context,
      [Context = QPointer<QObject>(Context), Handler = std::move(Handler)] {
        if (!Context)
          return;
        QTimer::singleShot(0, Context, [Context, Handler] {
          if (Context)
            Handler();
        });
      });
}

void ReleaseMenuAfterClose(RoundMenu *Menu) {
  QObject::connect(Menu, &RoundMenu::closed, Menu,
                   [Menu = QPointer<RoundMenu>(Menu)] {
                     QTimer::singleShot(0, qApp, [Menu] {
                       if (Menu)
                         Menu->deleteLater();
                     });
                   });
}

void ShowNotice(QWidget *Parent, InfoBar::Type Type, const QString &Title,
                const QString &Content, bool WriteToConsole = true) {
  if (WriteToConsole &&
      (Type == InfoBar::Type::ERROR || Type == InfoBar::Type::WARNING)) {
    QString Detail = Content.trimmed();
    Detail.replace('\n', "\n    ");
    const QString Prefix = Type == InfoBar::Type::ERROR ? "[!]" : "[WARN]";
    AppendConsoleOutput(QString("%1 %2: %3\n").arg(Prefix, Title, Detail));
  }
  {
    AegisNT::VisualNotificationKind Kind =
        AegisNT::VisualNotificationKind::Info;
    if (Type == InfoBar::Type::SUCCESS)
      Kind = AegisNT::VisualNotificationKind::Success;
    else if (Type == InfoBar::Type::WARNING)
      Kind = AegisNT::VisualNotificationKind::Warning;
    else if (Type == InfoBar::Type::ERROR)
      Kind = AegisNT::VisualNotificationKind::Error;
    AegisNT::PushVisualNotification(Kind, Title, Content.trimmed());
  }
  if (AegisNT::NlQtBridge::Notify(Parent, Title, Content)) return;
  QWidget *Target = Parent ? Parent->window() : QApplication::activeWindow();
  InfoBar::newInfoBar(Type, Title, Content, Qt::Horizontal, true, 3500,
                      InfoBar::Position::TOP_RIGHT, Target);
}

void ShowSuccessNotice(QWidget *Parent, const QString &Title,
                       const QString &Content) {
  ShowNotice(Parent, InfoBar::Type::SUCCESS, Title, Content);
}

void ShowErrorNotice(QWidget *Parent, const QString &Title,
                     const QString &Content, bool WriteToConsole = true) {
  ShowNotice(Parent, InfoBar::Type::ERROR, Title, Content, WriteToConsole);
}

void ShowWarningNotice(QWidget *Parent, const QString &Title,
                       const QString &Content, bool WriteToConsole = true) {
  ShowNotice(Parent, InfoBar::Type::WARNING, Title, Content, WriteToConsole);
}

// 页面(合并编译中先于主窗口定义)通过此钩子发托盘气泡,
// 主窗口 SetupTrayIcon 时注册实际实现。
static std::function<void(const QString &)> G_TrayNotifier;
void AegisNotifyTray(const QString &Message) {
  if (G_TrayNotifier)
    G_TrayNotifier(Message);
}

// 托盘「退出」统一入口（Fluent 与 ImGui 两套托盘菜单共用）：
// 先摘掉托盘图标，再结束事件循环。
// DLL 形态下 AegisDllEntry 的引导线程在事件循环返回、窗口析构之后调用
// FreeLibraryAndExitThread，模块因此从宿主进程卸载，DLL 文件不再被占用；
// 需要保留常驻行为时设置环境变量 ZZKEEP0000540000ZZ=1。
void RequestApplicationExit() {
#ifdef AEGIS_DLL_BUILD
  AegisDllHost::AppendInjectLog(L"tray.exit.requested");
#endif
  for (QWidget *Widget : QApplication::topLevelWidgets()) {
    if (auto *Tray = Widget->findChild<QSystemTrayIcon *>()) {
      Tray->hide();
    }
  }
  QApplication::quit();
}

// 设置页改完热键配置后由此通知主窗口重新注册(页面先于主窗口定义,
// 无法直接引用窗口类型)。主窗口构造时注册实现。
static std::function<QString()> G_HotkeyReapplier;
static std::function<QString()> G_ChatHotkeyReapplier;
QString ApplyRuntimeHotkeyConfiguration() {
  if (G_HotkeyReapplier)
    return G_HotkeyReapplier();
  return QStringLiteral("The main window is not ready to register a hotkey.");
}

QString ApplyRuntimeChatHotkeyConfiguration() {
  if (G_ChatHotkeyReapplier)
    return G_ChatHotkeyReapplier();
  return QStringLiteral("The main window is not ready to register a hotkey.");
}

bool IsToggleHotkeyEnabled() {
  // 兼容只有 HotkeyToggle 的旧配置；显式关闭的设置仍然优先。
  const bool HasShortcut =
      !ConfigurationValue("Application", "HotkeyToggle", "")
           .toString().trimmed().isEmpty();
  return ConfigurationValue("Application", "HotkeyToggleEnabled", HasShortcut)
      .toBool();
}

bool IsChatHotkeyEnabled() {
  const bool HasShortcut =
      !ConfigurationValue("Application", "HotkeyChat", "")
           .toString().trimmed().isEmpty();
  return ConfigurationValue("Application", "HotkeyChatEnabled", HasShortcut)
      .toBool();
}

bool ShowConfirmDialog(QWidget *Parent, const QString &Title,
                       const QString &Content, const QString &ConfirmText,
                       const QString &CancelText) {
  auto *Dialog = new MessageBoxBase(Parent ? Parent->window()
                                           : QApplication::activeWindow());
  Dialog->viewLayout()->setContentsMargins(28, 26, 28, 32);
  Dialog->setAttribute(Qt::WA_DeleteOnClose);
  Dialog->setWindowTitle(Title);
  auto *TitleLabel = MakeLabel(Title, 16, KTextPrimary, QFont::DemiBold);
  auto *ContentLabel = MakeLabel(Content, 12, KTextMuted);
  ContentLabel->setWordWrap(true);
  Dialog->viewLayout()->addWidget(TitleLabel);
  Dialog->viewLayout()->addWidget(ContentLabel);
  Dialog->yesButton()->setText(ConfirmText);
  Dialog->cancelButton()->setText(CancelText);
  QObject::connect(Dialog->yesButton(), &QPushButton::clicked, Dialog,
                   &QDialog::accept);
  QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog,
                   &QDialog::reject);
  return Dialog->exec() == QDialog::Accepted;
}

// 为独立 QDialog 应用全局主题(调色板 + 应用样式表 + FluentLabel 重着色)。
// 主窗口的样式表只作用于主窗口本身,独立对话框需要各自应用一次。
void ApplyDialogTheme(QWidget *Dialog) {
  ApplyConfiguredAppearance(Dialog);
  // 统一加大对话框内容边距：底部(按钮行)与右侧最多，避免控件/按钮贴边。
  if (QBoxLayout *Layout = qobject_cast<QBoxLayout *>(Dialog->layout())) {
    const QMargins Current = Layout->contentsMargins();
    Layout->setContentsMargins(Current.left() + 6, Current.top() + 4,
                               Current.right() + 6, Current.bottom() + 12);
  }
}

// 单项操作将结果回报给发起操作的页面。没有全局
// 任务或历史窗口；耗时操作在各自的通知中提供取消操作。
void ShowOperationResult(QWidget *Parent, const AegisNT::OperationTaskSnapshot &Result) {
  auto *Dialog = new QDialog(Parent ? Parent->window() : nullptr);
  Dialog->setAttribute(Qt::WA_DeleteOnClose);
  Dialog->setWindowTitle(Result.Title);
  Dialog->resize(900, 610);
  auto *Layout = new QVBoxLayout(Dialog);
  auto *Output = new PlainTextEdit(Dialog);
  Output->setReadOnly(true);
  QStringList Lines;
  Lines << TranslateText("%1: %2 completed, %3 failed").arg(TranslateText(Result.State)).arg(Result.Completed).arg(Result.Failed);
  std::function<void(const QString &, const QJsonValue &)> AppendValue;
  AppendValue = [&Lines, &AppendValue](const QString &Key, const QJsonValue &Value) {
    if (Value.isObject()) {
      const auto Object = Value.toObject();
      for (auto It = Object.begin(); It != Object.end(); ++It)
        AppendValue(Key.isEmpty() ? TranslateText(It.key()) : Key + "." + TranslateText(It.key()), It.value());
    } else if (Value.isArray()) {
      const auto Array = Value.toArray();
      for (int I = 0; I < Array.size(); ++I)
        AppendValue(Key + QString("[%1]").arg(I + 1), Array[I]);
    } else {
      Lines << Key + ": " + Value.toVariant().toString();
    }
  };
  for (const auto &Item : Result.Results) {
    Lines << "" << Item.Target << TranslateText(Item.State);
    if (!Item.Detail.isEmpty()) Lines << TranslateText(Item.Detail);
    if (!Item.FinalPath.isEmpty() && Item.FinalPath != Item.Target)
      Lines << TranslateText("Output: %1").arg(Item.FinalPath);
    if (Item.Win32Error || Item.NtStatus)
      Lines << QString("Win32: %1 / NTSTATUS: 0x%2").arg(Item.Win32Error).arg(quint32(Item.NtStatus), 8, 16, QChar('0'));
    AppendValue({}, Item.Data);
  }
  if (!Result.LogError.isEmpty()) Lines << TranslateText(Result.LogError);
  Output->setPlainText(Lines.join('\n'));
  InstallFluentScrollBar(Output, Qt::Vertical);
  auto *Close = MakeButton("Close", true);
  Layout->addWidget(Output, 1);
  Layout->addWidget(Close, 0, Qt::AlignRight);
  QObject::connect(Close, &QPushButton::clicked, Dialog, &QDialog::accept);
  ApplyDialogTheme(Dialog);
  Dialog->show();
}

void ObserveOperation(QWidget *Parent, std::shared_ptr<AegisNT::OperationTask> Task,
                      bool OpenDetails = false) {
  if (!Parent || !Task) return;
  auto *Progress = InfoBar::info(Task->Snapshot().Title, "Working...", Qt::Horizontal,
      false, -1, InfoBar::Position::TOP_RIGHT, Parent->window());
  auto *Cancel = MakeButton("Cancel");
  Progress->addWidget(Cancel);
  QObject::connect(Cancel, &QPushButton::clicked, Progress, [Task, Cancel] {
    Task->Cancel();
    Cancel->setText("Cancelling...");
    Cancel->setEnabled(false);
  });
  auto *Timer = new QTimer(Parent);
  const QPointer<InfoBar> ProgressGuard(Progress);
  QObject::connect(Parent, &QObject::destroyed, Progress, [Progress, Task] {
    Task->Cancel();
    Progress->close();
  });
  QObject::connect(Timer, &QTimer::timeout, Parent, [Parent, Task, Timer, ProgressGuard, OpenDetails] {
    const auto Result = Task->Snapshot();
    if (Result.State == "Running") return;
    Timer->stop();
    Timer->deleteLater();
    if (ProgressGuard) ProgressGuard->close();
    const auto Type = Result.State == "Cancelled" ? InfoBar::Type::WARNING :
        Result.Failed ? InfoBar::Type::ERROR : InfoBar::Type::SUCCESS;
    auto *Notice = InfoBar::newInfoBar(Type, Result.Title,
        QString("%1: %2 completed, %3 failed").arg(TranslateText(Result.State)).arg(Result.Completed).arg(Result.Failed),
        Qt::Horizontal, true, 8000, InfoBar::Position::TOP_RIGHT, Parent->window());
    auto *Details = MakeButton("Details");
    Notice->addWidget(Details);
    QObject::connect(Details, &QPushButton::clicked, Parent, [Parent, Result] { ShowOperationResult(Parent, Result); });
    if (OpenDetails) ShowOperationResult(Parent, Result);
  });
  Timer->start(200);
}

// 无边框对话框标题栏:支持按住拖动,右侧为 Fluent 图标关闭按钮。
class DialogTitleBarFrame : public QFrame {
public:
  explicit DialogTitleBarFrame(QWidget *Parent) : QFrame(Parent) {}

protected:
  void mousePressEvent(QMouseEvent *Event) override {
    if (Event->button() != Qt::LeftButton)
      return QFrame::mousePressEvent(Event);
    DragOffset = Event->globalPosition().toPoint() - window()->frameGeometry().topLeft();
    Event->accept();
  }

  void mouseMoveEvent(QMouseEvent *Event) override {
    if (!Event->buttons().testFlag(Qt::LeftButton))
      return QFrame::mouseMoveEvent(Event);
    window()->move(Event->globalPosition().toPoint() - DragOffset);
    Event->accept();
  }

private:
  QPoint DragOffset;
};

QFrame *CreateDialogTitleBar(QDialog *Dialog, const QString &Title) {
  Dialog->setWindowFlag(Qt::FramelessWindowHint);
  auto *TitleBar = new DialogTitleBarFrame(Dialog);
  TitleBar->setObjectName("TitleBar");
  TitleBar->setFixedHeight(36);
  auto *Layout = new QHBoxLayout(TitleBar);
  Layout->setContentsMargins(14, 0, 0, 0);
  Layout->setSpacing(0);
  auto *TitleLabel = MakeLabel(Title, 11, KTextPrimary, QFont::Normal);
  TitleLabel->setAttribute(Qt::WA_TransparentForMouseEvents);
  TitleLabel->setContentsMargins(2, 0, 12, 0);
  TitleLabel->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  Layout->addWidget(TitleLabel);
  Layout->addStretch();
  auto *CloseButton = MakeTitleBarButton("TitleBarClose", "Close", 36, TitleBar);
  CloseButton->setSystemIcon(QStyle::SP_TitleBarCloseButton);
  Layout->addWidget(CloseButton);
  QObject::connect(CloseButton, &QAbstractButton::clicked, Dialog,
                   &QDialog::reject);
  return TitleBar;
}

QString DescribeWin32ErrorMessage(DWORD ErrorCode) {
  QString Message = QString("Win32 error: %1").arg(ErrorCode);
  LPWSTR Buffer = nullptr;
  const DWORD Length = FormatMessageW(
      FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
          FORMAT_MESSAGE_IGNORE_INSERTS,
      nullptr, ErrorCode, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
      reinterpret_cast<LPWSTR>(&Buffer), 0, nullptr);
  if (Length != 0 && Buffer != nullptr) {
    const QString Reason = QString::fromWCharArray(Buffer).trimmed();
    if (!Reason.isEmpty())
      Message += "\nReason: " + Reason;
  }
  if (Buffer != nullptr)
    LocalFree(Buffer);
  return Message;
}

QString DescribeSetTokenError(DWORD ErrorCode) {
  switch (ErrorCode) {
  case ERROR_NOT_FOUND:
    return "Token operation failed: the kernel driver could not locate the "
           "process token layout on this system build.";
  case ERROR_INVALID_PARAMETER:
    return "Token operation failed: the source or target process parameter was "
           "invalid.";
  default:
    return QString("Token operation failed (error %1).").arg(ErrorCode);
  }
}

QString DescribeLaunchAsError(ULONG AccountType, DWORD ErrorCode) {
  switch (ErrorCode) {
  case ERROR_NOT_FOUND:
    return AccountType == ACCOUNT_TYPE_TRUSTEDINSTALLER
               ? "Process launch failed: TrustedInstaller is not running or "
                 "its token source could not be resolved."
               : "Process launch failed: the source account process could not "
                 "be resolved by the driver.";
  case ERROR_INVALID_PARAMETER:
    return "Process launch failed: the executable path could not be converted "
           "to a Win32 launch path or the account type was invalid.";
  case ERROR_ACCESS_DENIED:
    return "Process launch failed: the driver rejected the token assignment "
           "for the suspended process.";
  default:
    return QString("Process launch failed (error %1).").arg(ErrorCode);
  }
}

bool ConvertExecutablePathToDevicePath(const QString &Path, QString &NtPath) {
  QString NativePath = QDir::toNativeSeparators(Path);
  if (NativePath.startsWith("\\Device\\", Qt::CaseInsensitive)) {
    NtPath = NativePath;
    return true;
  }
  if (NativePath.startsWith("\\\\")) {
    NtPath = "\\Device\\Mup" + NativePath.mid(1);
    return true;
  }
  if (NativePath.size() < 3 || NativePath.at(1) != ':')
    return false;

  const QString Drive = NativePath.left(2);
  std::vector<wchar_t> DeviceBuffer(32768, L'\0');
  if (QueryDosDeviceW(reinterpret_cast<LPCWSTR>(Drive.utf16()),
                      DeviceBuffer.data(),
                      static_cast<DWORD>(DeviceBuffer.size())) == 0)
    return false;
  NtPath = QString::fromWCharArray(DeviceBuffer.data()) + NativePath.mid(2);
  return NtPath.startsWith("\\Device\\", Qt::CaseInsensitive);
}

bool ConvertDriverServiceImagePath(const QString &Path, QString &KernelPath) {
  const QString NativePath = QDir::toNativeSeparators(Path.trimmed());
  if (NativePath.isEmpty())
    return false;

  if (NativePath.startsWith("\\??\\", Qt::CaseInsensitive) ||
      NativePath.startsWith("\\SystemRoot\\", Qt::CaseInsensitive)) {
    KernelPath = NativePath;
    return true;
  }

  if (NativePath.startsWith("\\Device\\", Qt::CaseInsensitive)) {
    KernelPath = NativePath;
    return true;
  }

  if (NativePath.startsWith("\\\\")) {
    KernelPath = "\\??\\UNC" + NativePath.mid(1);
    return true;
  }

  if (NativePath.size() >= 3 && NativePath.at(1) == ':' &&
      (NativePath.at(2) == '\\' || NativePath.at(2) == '/')) {
    KernelPath = "\\??\\" + NativePath;
    return true;
  }

  return false;
}

void ShowLaunchAsDialog(QWidget *Parent) {
  auto *Dialog = new MessageBoxBase(Parent ? Parent->window()
                                           : QApplication::activeWindow());
  Dialog->viewLayout()->setContentsMargins(28, 26, 28, 32);
  Dialog->setAttribute(Qt::WA_DeleteOnClose);
  Dialog->setWindowTitle("Run");

  auto *Title = MakeLabel("Run Process", 16, KTextPrimary, QFont::DemiBold);
  auto *Description = MakeLabel(
      "Launch an executable as SYSTEM or TrustedInstaller.", 12, KTextMuted);
  Description->setWordWrap(true);

  auto *Form = new QWidget;
  auto *Grid = new QGridLayout(Form);
  Grid->setContentsMargins(0, 0, 0, 0);
  Grid->setHorizontalSpacing(10);
  Grid->setVerticalSpacing(10);

  auto *Context = new ComboBox;
  Context->addItems({"SYSTEM", "TrustedInstaller"});
  Context->setCurrentIndex(0);
  auto *Executable = new LineEdit;
  Executable->setPlaceholderText("Select an executable");
  auto *Arguments = new LineEdit;
  Arguments->setPlaceholderText("Arguments (currently unsupported)");
  for (auto *Edit : {Executable, Arguments}) {
    const QString Hint = TranslateText(Edit->placeholderText());
    const QMargins Margins = Edit->textMargins();
    Edit->setMinimumWidth(Edit->fontMetrics().horizontalAdvance(Hint) +
                          Margins.left() + Margins.right() + 32);
  }
  auto *FullPrivileges = new CheckBox("Enable Full Privileges");
  auto *Browse = MakeButton("Browse");

  Grid->addWidget(
      MakeLabel("Security context", 10, KTextPrimary, QFont::DemiBold), 0, 0);
  Grid->addWidget(Context, 0, 1, 1, 2);
  Grid->addWidget(MakeLabel("Executable", 10, KTextPrimary, QFont::DemiBold), 1,
                  0);
  Grid->addWidget(Executable, 1, 1);
  Grid->addWidget(Browse, 1, 2);
  Grid->addWidget(MakeLabel("Arguments", 10, KTextPrimary, QFont::DemiBold), 2,
                  0);
  Grid->addWidget(Arguments, 2, 1, 1, 2);
  Grid->addWidget(FullPrivileges, 3, 1, 1, 2);
  Grid->setColumnStretch(1, 1);

  Dialog->viewLayout()->addWidget(Title);
  Dialog->viewLayout()->addWidget(Description);
  Dialog->viewLayout()->addWidget(Form);
  Dialog->yesButton()->setText("Run");
  Dialog->cancelButton()->setText("Cancel");

  QObject::connect(Browse, &QPushButton::clicked, Dialog, [Dialog, Executable] {
    const QString Path = FluentFileDialog::getOpenFileName(
        Dialog, "Select executable", QString(),
        "Executable files (*.exe);;All files (*.*)");
    if (!Path.isEmpty())
      Executable->setText(QDir::toNativeSeparators(Path));
  });
  QObject::connect(
      Dialog->yesButton(), &QPushButton::clicked, Dialog,
      [Dialog, Parent, Context, Executable, Arguments, FullPrivileges] {
        const QString Path = Executable->text().trimmed();
        QString NtPath;
        ULONG ProcessId = 0;
        if (Path.isEmpty() || !QFileInfo::exists(Path)) {
          ShowWarningNotice(Parent, "Run",
                            "Select an existing executable file.");
          return;
        }
        if (!Arguments->text().trimmed().isEmpty()) {
          ShowWarningNotice(
              Parent, "Run",
              "The current LaunchAs backend supports executable paths only.");
          return;
        }
        if (!ConvertExecutablePathToDevicePath(Path, NtPath)) {
          ShowErrorNotice(
              Parent, "Run",
              "Unable to convert the executable path to a kernel device path.");
          return;
        }
        const ULONG AccountType = Context->currentIndex() == 0
                                      ? ACCOUNT_TYPE_SYSTEM
                                      : ACCOUNT_TYPE_TRUSTEDINSTALLER;
        if (!LaunchAs(AccountType, NtPath.toStdWString().c_str(), &ProcessId)) {
          ShowErrorNotice(
              Parent, "Run",
              DescribeLaunchAsError(AccountType, G_LastAegisCoreError));
          return;
        }
        ShowSuccessNotice(
            Parent, "Run",
            AccountType == ACCOUNT_TYPE_SYSTEM
                ? QString("Process launched as SYSTEM with pid %1.")
                      .arg(ProcessId)
                : QString("Process launched as TrustedInstaller with pid  %1.")
                      .arg(ProcessId));
        if (FullPrivileges->isChecked()) {
          SetProcessPreviousMode(ProcessId);
        }
        Dialog->accept();
      });
  QObject::connect(Dialog->cancelButton(), &QPushButton::clicked, Dialog,
                   &QDialog::reject);
  Dialog->show();
}

QWidget *WrapPage(QWidget *Body) {
  auto *Page = new QWidget;
  auto *Layout = new QVBoxLayout(Page);
  Layout->setContentsMargins(0, 0, 0, 0);
  Layout->addWidget(Body);
  return Page;
}

class InformationOverviewPage final : public QWidget {
public:
  InformationOverviewPage(QWidget *Parent = nullptr) : QWidget(Parent) {
    auto *RootLayout = new QVBoxLayout(this);
    RootLayout->setContentsMargins(0, 0, 0, 0);
    RootLayout->setSpacing(0);

    auto *Content = new QWidget;
    Content->setObjectName("InformationContent");
    Content->setAutoFillBackground(false);
    auto *Layout = new QVBoxLayout(Content);
    Layout->setContentsMargins(8, 18, 8, 24);
    Layout->setSpacing(16);

    const QString Computer = QProcessEnvironment::systemEnvironment().value(
        "COMPUTERNAME", "Unknown");
    const QString User =
        QProcessEnvironment::systemEnvironment().value("USERNAME", "Unknown");

    auto *Hero = new LiquidGlassCard;
    Hero->setObjectName("NlInformationHero");
    Hero->setProperty("NlAvatarText", User.isEmpty() ? "U" : User.left(1).toUpper());
    Hero->setBorderRadius(10);
    Hero->setMinimumHeight(150);
    auto *HeroLayout = new QHBoxLayout(Hero);
    HeroLayout->setContentsMargins(18, 16, 20, 16);
    HeroLayout->setSpacing(18);

    auto *Avatar =
        new BodyLabel(QString(User.isEmpty() ? "U" : User.left(1).toUpper()));
    Avatar->setFixedSize(82, 82);
    Avatar->setAlignment(Qt::AlignCenter);
    Avatar->setStyleSheet(
        QString("background:%1; color:white; border-radius:41px; "
                "font-size:28px; font-weight:700;")
            .arg(ConfiguredColor("AccentColor", KAccent).name()));
    HeroLayout->addWidget(Avatar, 0, Qt::AlignVCenter);

    auto *HeroText = new QVBoxLayout;
    HeroText->setContentsMargins(8, 4, 0, 4);
    HeroText->setSpacing(6);
    HeroText->addWidget(MakeLabel(QString("Hello, %1").arg(User), 19,
                                  KTextPrimary, QFont::DemiBold));
    HeroText->addWidget(
        MakeLabel(QString("Signed in on %1").arg(Computer), 12, KTextMuted));
    auto *QuoteLabel =
        MakeLabel(RandomInformationQuote(), 12, KTextPrimary, QFont::Medium);
    QuoteLabel->setWordWrap(true);
    HeroText->addWidget(QuoteLabel);
    HeroText->addStretch();
    HeroLayout->addLayout(HeroText, 1);

    auto *HeroPickerColumn = new QVBoxLayout;
    HeroPickerColumn->setContentsMargins(0, 0, 0, 0);
    HeroPickerColumn->setSpacing(8);
    HeroPickerColumn->addWidget(
        MakeLabel("Date", 11, KTextMuted, QFont::Medium), 0, Qt::AlignLeft);
    HeroDateEdit = new ZhDatePicker(this);
    HeroDateEdit->setMinimumWidth(170);
    HeroDateEdit->setDate(QDate::currentDate());
    HeroPickerColumn->addWidget(HeroDateEdit, 0, Qt::AlignLeft);
    HeroPickerColumn->addWidget(
        MakeLabel("Time", 11, KTextMuted, QFont::Medium), 0, Qt::AlignLeft);
    HeroTimeEdit = new TimePicker(this, true);
    HeroTimeEdit->setMinimumWidth(170);
    HeroPickerColumn->addWidget(HeroTimeEdit, 0, Qt::AlignLeft);
    HeroPickerColumn->addStretch();
    HeroLayout->addLayout(HeroPickerColumn, 0);

    auto *HeroHost = new QWidget;
    auto *HeroHostLayout = new QHBoxLayout(HeroHost);
    HeroHostLayout->setContentsMargins(-6, 0, -6, 0);
    HeroHostLayout->setSpacing(0);
    HeroHostLayout->addWidget(Hero);
    Layout->addWidget(HeroHost);

    auto *OverviewCard = new LiquidGlassCard;
    OverviewCard->setBorderRadius(10);
    OverviewCard->setMinimumHeight(248);
    auto *OverviewLayout = new QHBoxLayout(OverviewCard);
    OverviewLayout->setContentsMargins(24, 24, 28, 24);
    OverviewLayout->setSpacing(30);

    auto *OverviewArtworkHost = new QWidget;
    OverviewArtworkHost->setObjectName("NlOverviewArtwork");
    OverviewArtworkHost->setProperty("NlIcon", QIcon(ApplicationIconFitPixmap(QSize(248, 248))));
    OverviewArtworkHost->setFixedSize(248, 248);
    auto *OverviewArtworkLayout = new QVBoxLayout(OverviewArtworkHost);
    OverviewArtworkLayout->setContentsMargins(0, 0, 0, 0);
    OverviewArtworkLayout->setSpacing(0);
    OverviewArtworkLayout->addWidget(
        MakeApplicationIconFitWidget(QSize(248, 248)), 0, Qt::AlignCenter);
    OverviewLayout->addWidget(OverviewArtworkHost, 0, Qt::AlignVCenter);

    auto *OverviewText = new QVBoxLayout;
    OverviewText->setContentsMargins(8, 6, 0, 6);
    OverviewText->setSpacing(8);
    OverviewText->addWidget(
        MakeLabel("Information", 20, KTextPrimary, QFont::DemiBold));
    auto *HeroDescription =
        MakeLabel("Kernel and user-mode inspection workspace with runtime "
                  "status, hardware telemetry, and environment summary.",
                  12, KTextMuted);
    HeroDescription->setWordWrap(true);
    OverviewText->addWidget(HeroDescription);
    OverviewText->addWidget(MakeLabel(
        QString("System management toolkit  |  v%1").arg(KApplicationVersion),
        12, KTextMuted));
    OverviewText->addStretch();
    OverviewLayout->addLayout(OverviewText, 1);
    Layout->addWidget(OverviewCard);

    const auto AddSection = [Layout](const QString &Title,
                                     const QString &Description) {
      Layout->addWidget(new InformationSectionHeader(Title, Description));
    };

    const QString TestSigning = QueryTestSigning();
    const QString Npcap = QueryNpcap();
    const QString Certificate = CertificateState();
    AddSection("Runtime environment",
               "Pre-flight items required by kernel-assisted features and "
               "traffic monitoring.");

    auto *RuntimeCard = new LiquidGlassCard;
    RuntimeCard->setBorderRadius(10);
    auto *RuntimeLayout = new QVBoxLayout(RuntimeCard);
    RuntimeLayout->setContentsMargins(16, 16, 16, 16);
    RuntimeLayout->setSpacing(10);
    RuntimeLayout->addWidget(new InformationItem(
        Fluent::IconType::ACCEPT, "TestSigning",
        "Windows test-signing mode required by kernel tools.", TestSigning));
    RuntimeLayout->addWidget(new InformationItem(
        Fluent::IconType::CONNECT, "Npcap Service",
        "Packet capture service used by network monitoring.", Npcap));
    RuntimeLayout->addWidget(new InformationItem(
        Fluent::IconType::CERTIFICATE, "HTTP Certificate",
        "Root certificate used for HTTP traffic inspection.", Certificate));
    if (TestSigning != "Enabled" || Npcap != "Running" ||
        Certificate != "Certificate available") {
      RuntimeLayout->addWidget(new InformationNoticeCard(
          Fluent::IconType::INFO, "Runtime requirements incomplete",
          "TestSigning, Npcap, and the HTTP certificate should all be "
          "available before using kernel and monitor features.",
          QColor("#B58A18")));
    }
    Layout->addWidget(RuntimeCard);

    const QString Manufacturer = QuerySystemManufacturer();
    const QString Model = QuerySystemModel();
    const QString Cpu = QueryCpuName();
    CachedCpuName = Cpu;
    const QString Board = QueryBoardName();
    const QString Bios = QueryBiosName();
    const QString Graphics = QueryGraphicsAdapters();
    const QString MemoryInstalled = QueryMemoryInstalled();
    const SYSTEM_INFO SystemInfo = [] {
      SYSTEM_INFO Value{};
      GetNativeSystemInfo(&Value);
      return Value;
    }();
    CachedProcessorCount = SystemInfo.dwNumberOfProcessors;
    CachedCpuArchitecture = QSysInfo::currentCpuArchitecture();
    WindowsDirectory = QueryWindowsVolumePath();

    AddSection("Performance dashboards",
               "Utilization, Windows volume capacity, and network rates sampled "
               "every second. Collapse any card to fold all four together.");
    auto *DashboardSurface = new LiquidGlassCard;
    DashboardSurface->setBorderRadius(10);
    auto *DashboardSurfaceLayout = new QVBoxLayout(DashboardSurface);
    DashboardSurfaceLayout->setContentsMargins(16, 16, 16, 16);
    DashboardSurfaceLayout->setSpacing(0);

    auto *DashboardContainer = new QWidget;
    auto *DashboardLayout = new QGridLayout(DashboardContainer);
    DashboardLayout->setContentsMargins(0, 0, 0, 0);
    DashboardLayout->setHorizontalSpacing(12);
    DashboardLayout->setVerticalSpacing(12);

    CpuDashboard =
        new PerformanceDashboardCard(Fluent::IconType::DEVELOPER_TOOLS, "CPU",
                                     "Processor utilization and topology.");
    MemoryDashboard = new PerformanceDashboardCard(
        Fluent::IconType::TILES, "Memory",
        "Physical memory pressure and commit usage.");
    DiskDashboard = new PerformanceDashboardCard(
        Fluent::IconType::FOLDER, "Disk",
        "Windows volume capacity and free space.");
    NetworkDashboard = new PerformanceDashboardCard(
        Fluent::IconType::GLOBE, "Network",
        "Aggregate receive and transmit throughput.");

    DashboardLayout->addWidget(CpuDashboard, 0, 0);
    DashboardLayout->addWidget(MemoryDashboard, 0, 1);
    DashboardLayout->addWidget(DiskDashboard, 1, 0);
    DashboardLayout->addWidget(NetworkDashboard, 1, 1);
    DashboardLayout->setColumnStretch(0, 1);
    DashboardLayout->setColumnStretch(1, 1);
    DashboardSurfaceLayout->addWidget(DashboardContainer);
    Layout->addWidget(DashboardSurface);

    const auto SyncDashboards = [this](bool Expanded) {
      if (CpuDashboard)
        CpuDashboard->SetExpanded(Expanded);
      if (MemoryDashboard)
        MemoryDashboard->SetExpanded(Expanded);
      if (DiskDashboard)
        DiskDashboard->SetExpanded(Expanded);
      if (NetworkDashboard)
        NetworkDashboard->SetExpanded(Expanded);
    };
    CpuDashboard->SetToggleHandler(SyncDashboards);
    MemoryDashboard->SetToggleHandler(SyncDashboards);
    DiskDashboard->SetToggleHandler(SyncDashboards);
    NetworkDashboard->SetToggleHandler(SyncDashboards);

    AddSection("Hardware profile",
               "Firmware, processor, graphics, and storage details detected "
               "from the current machine.");
    auto *HardwareCard = new LiquidGlassCard;
    HardwareCard->setBorderRadius(10);
    auto *HardwareLayout = new QGridLayout(HardwareCard);
    HardwareLayout->setContentsMargins(16, 16, 16, 16);
    HardwareLayout->setHorizontalSpacing(12);
    HardwareLayout->setVerticalSpacing(12);
    SystemDriveItem = new InformationItem(
        Fluent::IconType::FOLDER, "System Drive",
        "Windows installation volume and current used capacity.", "Unknown");
    const QList<QWidget *> HardwareItems = {
        new InformationItem(Fluent::IconType::APPLICATION, "Computer",
                            "Current Windows device name.", Computer),
        new InformationItem(Fluent::IconType::PEOPLE, "Manufacturer",
                            "System vendor reported by firmware.",
                            Manufacturer.isEmpty() ? "Unknown" : Manufacturer),
        new InformationItem(Fluent::IconType::APPLICATION, "Model",
                            "System product model exposed by firmware.",
                            Model.isEmpty() ? "Unknown" : Model),
        new InformationItem(Fluent::IconType::DEVELOPER_TOOLS, "Processor",
                            "Primary CPU identification string.",
                            Cpu.isEmpty() ? "Unknown" : Cpu),
        new InformationItem(Fluent::IconType::LAYOUT, "Logical Processors",
                            "Online CPU execution contexts.",
                            QString::number(SystemInfo.dwNumberOfProcessors)),
        new InformationItem(Fluent::IconType::PHOTO, "Graphics",
                            "Active display adapters currently attached.",
                            Graphics.isEmpty() ? "Unknown" : Graphics),
        new InformationItem(Fluent::IconType::TILES, "Installed Memory",
                            "Total visible physical memory.", MemoryInstalled),
        new InformationItem(Fluent::IconType::LAYOUT, "Mainboard",
                            "Baseboard manufacturer and product.",
                            Board.isEmpty() ? "Unknown" : Board),
        new InformationItem(Fluent::IconType::INFO, "BIOS",
                            "Firmware vendor and exported version.",
                            Bios.isEmpty() ? "Unknown" : Bios),
        SystemDriveItem};
    for (int Index = 0; Index < HardwareItems.size(); ++Index)
      HardwareLayout->addWidget(HardwareItems[Index], Index / 2, Index % 2);
    HardwareLayout->setColumnStretch(0, 1);
    HardwareLayout->setColumnStretch(1, 1);
    Layout->addWidget(HardwareCard);

    const quint64 UptimeMs = GetTickCount64();
    const QDateTime BootTime =
        QDateTime::currentDateTime().addMSecs(-static_cast<qint64>(UptimeMs));
    AddSection("Software profile", "Operating system, boot state, and current "
                                   "process runtime information.");
    auto *SoftwareCard = new LiquidGlassCard;
    SoftwareCard->setBorderRadius(10);
    auto *SoftwareLayout = new QGridLayout(SoftwareCard);
    SoftwareLayout->setContentsMargins(16, 16, 16, 16);
    SoftwareLayout->setHorizontalSpacing(12);
    SoftwareLayout->setVerticalSpacing(12);
    const QList<QWidget *> SoftwareItems = {
        new InformationItem(Fluent::IconType::GLOBE, "Operating System",
                            "Edition, release channel, and build number.",
                            QueryWindowsVersionText()),
        new InformationItem(
            Fluent::IconType::COMMAND_PROMPT, "Kernel",
            "Kernel family and architecture used by the current process.",
            QString("%1  |  %2")
                .arg(QSysInfo::kernelVersion(),
                     QSysInfo::currentCpuArchitecture())),
        new InformationItem(Fluent::IconType::INFO, "Boot Time",
                            "Estimated local boot timestamp.",
                            BootTime.toString("yyyy-MM-dd HH:mm:ss")),
        new InformationItem(Fluent::IconType::STOP_WATCH, "Uptime",
                            "Elapsed time since the last system boot.",
                            FormatDuration(UptimeMs)),
        new InformationItem(
            Fluent::IconType::TILES, "Runtime",
            "Application framework and release version.",
            QString("Qt %1  |  v%2").arg(QT_VERSION_STR, KApplicationVersion)),
        new InformationItem(
            Fluent::IconType::COMMAND_PROMPT, "Process",
            "Current process ID and executable name.",
            QString("%1  |  PID %2")
                .arg(QFileInfo(QCoreApplication::applicationFilePath())
                         .fileName())
                .arg(QCoreApplication::applicationPid())),
        new InformationItem(
            Fluent::IconType::HOME, "Application Path",
            "Runtime directory used by configuration and modules.",
            QDir::toNativeSeparators(AegisRuntimeDirPath()))};
    for (int Index = 0; Index < SoftwareItems.size(); ++Index)
      SoftwareLayout->addWidget(SoftwareItems[Index], Index / 2, Index % 2);
    SoftwareLayout->setColumnStretch(0, 1);
    SoftwareLayout->setColumnStretch(1, 1);
    Layout->addWidget(SoftwareCard);

    Layout->addStretch();

    auto *Scroll = new ScrollArea;
    InstallFluentScrollBar(Scroll, Qt::Vertical);
    Scroll->setObjectName("InformationScroll");
    Scroll->setWidgetResizable(true);
    Scroll->setFrameShape(QFrame::NoFrame);
    Scroll->viewport()->setAutoFillBackground(false);
    Scroll->setWidget(Content);
    RootLayout->addWidget(Scroll);

    UpdateHeroClock();
    UpdateCpu();
    UpdateMemory();
    DiskDashboard->UpdateDashboard(-1, "Unknown", "Waiting for sample", "-", "-",
                                   "Capacity used");
    NetworkDashboard->UpdateRateDashboard(false, 0, 0, "Waiting for sample",
                                          "-", "-", "-");
    RefreshTimer = new QTimer(this);
    RefreshTimer->setInterval(1000);
    QObject::connect(RefreshTimer, &QTimer::timeout, this, [this] {
      UpdateHeroClock();
      if (isVisible())
        UpdatePerformance();
    });
  }

protected:
  void showEvent(QShowEvent *Event) override {
    QWidget::showEvent(Event);
    CpuSampler = {};
    NetworkSampler.Reset();
    NetworkDashboard->UpdateRateDashboard(false, 0, 0, "Waiting for sample",
                                          "-", "-", "-");
    RefreshTimer->start();
    UpdateHeroClock();
    UpdatePerformance();
  }

  void hideEvent(QHideEvent *Event) override {
    RefreshTimer->stop();
    CpuSampler = {};
    NetworkSampler.Reset();
    DiscardPendingSample = bool(PendingSample);
    QWidget::hideEvent(Event);
  }

private:
  struct StorageNetworkSample {
    bool DiskReady = false;
    quint64 DiskTotal = 0;
    quint64 DiskFree = 0;
    QString DiskRootPath;
    NetworkTrafficSnapshot Network;
    qint64 SampleTime = 0;
  };

  struct PendingPerformanceSample {
    StorageNetworkSample Value;
    std::atomic_bool Ready{false};
  };

  void UpdateHeroClock() {
    if (!HeroDateEdit || !HeroTimeEdit)
      return;
    const QDateTime Current = QDateTime::currentDateTime();
    HeroDateEdit->setDate(Current.date());
    HeroTimeEdit->setTime(Current.time());
  }

  void UpdatePerformance() {
    if (!isVisible())
      return;
    UpdateCpu();
    UpdateMemory();
    UpdateStorageAndNetwork();
  }

  void UpdateCpu() {
    const int Usage = CpuSampler.Sample();

    CpuDashboard->UpdateDashboard(
        Usage, Usage < 0 ? "Unknown" : QString::number(Usage) + "%",
        QString("%1 logical processor(s)").arg(CachedProcessorCount),
        QString("Architecture: %1").arg(CachedCpuArchitecture),
        CachedCpuName.isEmpty() ? "CPU name unavailable" : CachedCpuName,
        "CPU utilization");
  }

  void UpdateMemory() {
    MEMORYSTATUSEX Memory{};
    Memory.dwLength = sizeof(Memory);
    if (!GlobalMemoryStatusEx(&Memory) || Memory.ullTotalPhys == 0 ||
        Memory.ullAvailPhys > Memory.ullTotalPhys) {
      MemoryDashboard->UpdateDashboard(-1, "Unknown", "Memory data unavailable",
                                       "-", "-", "Physical memory used");
      return;
    }
    const quint64 UsedPhysical = Memory.ullTotalPhys > Memory.ullAvailPhys
                                     ? Memory.ullTotalPhys - Memory.ullAvailPhys
                                     : 0;
    PERFORMANCE_INFORMATION Performance{};
    Performance.cb = sizeof(Performance);
    QString CommitText = "Commit data unavailable";
    if (GetPerformanceInfo(&Performance, sizeof(Performance)) &&
        Performance.PageSize > 0 &&
        Performance.CommitTotal <= Performance.CommitLimit &&
        Performance.CommitLimit <= std::numeric_limits<quint64>::max() / Performance.PageSize) {
      CommitText = QString("Committed: %1 / %2")
          .arg(FormatBytes(static_cast<quint64>(Performance.CommitTotal) * Performance.PageSize),
               FormatBytes(static_cast<quint64>(Performance.CommitLimit) * Performance.PageSize));
    }
    const int Usage = qRound(100.0 * UsedPhysical / Memory.ullTotalPhys);
    MemoryDashboard->UpdateDashboard(
        Usage, QString::number(Usage) + "%",
        QString("Physical: %1 / %2")
            .arg(FormatBytes(UsedPhysical), FormatBytes(Memory.ullTotalPhys)),
        QString("Available: %1").arg(FormatBytes(Memory.ullAvailPhys)),
        CommitText, "Physical memory used");
  }

  void UpdateStorageAndNetwork() {
    if (PendingSample) {
      if (!PendingSample->Ready.load(std::memory_order_acquire))
        return;
      const StorageNetworkSample Sample = std::move(PendingSample->Value);
      PendingSample.reset();
      if (!DiscardPendingSample) {
        UpdateDisk(Sample);
        UpdateNetwork(Sample.Network, Sample.SampleTime);
      }
      DiscardPendingSample = false;
    }

    // 缓慢的卷或网卡查询既不能阻塞事件循环，也不能再启动
    // 另一个采样器。后台任务只持有值副本；销毁本页面或应用程序
    // 时绝不会遗留任何指向 QWidget 的回调。
    const QString Directory = WindowsDirectory;
    auto State = std::make_shared<PendingPerformanceSample>();
    PendingSample = State;
    try {
      const bool Started = AegisNT::StartBackgroundWork([Directory, State] {
        StorageNetworkSample Sample;
        try {
          if (!Directory.isEmpty()) {
            const QStorageInfo Storage(Directory);
            if (Storage.isValid() && Storage.isReady() &&
                Storage.bytesTotal() > 0 && Storage.bytesFree() >= 0 &&
                Storage.bytesFree() <= Storage.bytesTotal()) {
              Sample.DiskReady = true;
              Sample.DiskTotal = static_cast<quint64>(Storage.bytesTotal());
              Sample.DiskFree = static_cast<quint64>(Storage.bytesFree());
              Sample.DiskRootPath = Storage.rootPath();
            }
          }
        } catch (...) {
          // 卷查询失败独立发布未知状态，不阻止本轮网卡采样。
        }
        try {
          Sample.Network = QueryNetworkTrafficSnapshot();
        } catch (...) {
          // 即使查询/分配失败也要发布完成标志，让下一次定时器重试。
        }
        Sample.SampleTime = static_cast<qint64>(GetTickCount64());
        State->Value = std::move(Sample);
        State->Ready.store(true, std::memory_order_release);
      });
      if (!Started) {
        State->Value.SampleTime = static_cast<qint64>(GetTickCount64());
        State->Ready.store(true, std::memory_order_release);
      }
    } catch (...) {
      PendingSample.reset();
      StorageNetworkSample Sample;
      Sample.SampleTime = static_cast<qint64>(GetTickCount64());
      UpdateDisk(Sample);
      UpdateNetwork(Sample.Network, Sample.SampleTime);
    }
  }

  void UpdateDisk(const StorageNetworkSample &Sample) {
    if (!Sample.DiskReady || Sample.DiskTotal == 0 ||
        Sample.DiskFree > Sample.DiskTotal) {
      DiskDashboard->UpdateDashboard(-1, "Unknown", "Volume data unavailable",
                                     "-", "-", "Capacity used", Sample.SampleTime);
      SystemDriveItem->SetValue("Unknown");
      return;
    }
    const quint64 Total = Sample.DiskTotal;
    const quint64 Free = Sample.DiskFree;
    const quint64 Used = Total - Free;
    const int Usage = qRound((Used * 100.0) / Total);
    DiskDashboard->UpdateDashboard(
        Usage, QString::number(Usage) + "%",
        QString("Drive: %1").arg(QDir::toNativeSeparators(Sample.DiskRootPath)),
        QString("Used: %1 / %2").arg(FormatBytes(Used), FormatBytes(Total)),
        QString("Free: %1").arg(FormatBytes(Free)), "Capacity used", Sample.SampleTime);
    SystemDriveItem->SetValue(
        QString("%1  |  %2 used")
            .arg(QDir::toNativeSeparators(Sample.DiskRootPath),
                 FormatBytes(Used)));
  }

  void UpdateNetwork(const NetworkTrafficSnapshot &Current,
                     qint64 CurrentSampleTime) {
    const auto Rates = NetworkSampler.Sample(Current, CurrentSampleTime);
    if (!Current.Available) {
      NetworkDashboard->UpdateRateDashboard(false, 0, 0, "Unknown",
                                            "Network counters unavailable", "-", "-",
                                            CurrentSampleTime);
      return;
    }

    QString Scope = Current.Interfaces.isEmpty()
                        ? "No connected adapters"
                        : Current.PhysicalOnly ? "Physical adapters" : "Active virtual adapters";
    if (Rates.Available) {
      Scope = Current.Interfaces.isEmpty()
          ? QString("No connected adapters | Sample interval: %1 ms").arg(Rates.IntervalMs)
          : (Current.PhysicalOnly
                 ? QString("Physical adapters | Sample interval: %1 ms")
                 : QString("Active virtual adapters | Sample interval: %1 ms")).arg(Rates.IntervalMs);
    }
    NetworkDashboard->UpdateRateDashboard(
        Rates.Available, Rates.ReceiveRate, Rates.SendRate,
        Rates.Available ? QString("D %1 | U %2").arg(FormatRate(Rates.ReceiveRate), FormatRate(Rates.SendRate))
                        : QString("Waiting for sample"),
        QString("Adapter bytes received: %1").arg(FormatBytes(Current.InBytes)),
        QString("Adapter bytes sent: %1").arg(FormatBytes(Current.OutBytes)),
        Scope, CurrentSampleTime, Rates.IntervalMs);
  }

  QTimer *RefreshTimer = nullptr;
  PerformanceDashboardCard *CpuDashboard = nullptr;
  PerformanceDashboardCard *MemoryDashboard = nullptr;
  PerformanceDashboardCard *DiskDashboard = nullptr;
  PerformanceDashboardCard *NetworkDashboard = nullptr;
  ZhDatePicker *HeroDateEdit = nullptr;
  TimePicker *HeroTimeEdit = nullptr;
  AegisNT::CpuUsageSampler CpuSampler;
  NetworkTrafficRateSampler NetworkSampler;
  QString CachedCpuName;
  QString CachedCpuArchitecture;
  DWORD CachedProcessorCount = 0;
  QString WindowsDirectory;
  InformationItem *SystemDriveItem = nullptr;
  std::shared_ptr<PendingPerformanceSample> PendingSample;
  bool DiscardPendingSample = false;
};

QWidget *CreateInformationPage() { return new InformationOverviewPage; }

#include "Source/UI/Pages/TaskManagerPage.cpp"

QWidget *CreateTaskPage() { return new TaskManagerPage; }

#include "Source/UI/Pages/MonitorPage.cpp"

QWidget *CreateMonitorPage() { return new MonitorManagerPage; }

#include "Source/UI/Pages/RegistryPage.cpp"

QWidget *CreateRegistryPage() { return new RegistryManagerPage; }

#include "Source/UI/Pages/FilePage.cpp"

QWidget *CreateFilePage() { return new FileExplorerPage; }

#include "Source/UI/Pages/WindowPage.cpp"

QWidget *CreateWindowPage() { return new WindowManagerPage; }

#include "Source/UI/Pages/DiskPage.cpp"

#include "Source/UI/Pages/MemoryPage.cpp"

#include "Source/UI/Pages/TablePage.cpp"

#include "Source/UI/Pages/CallbackPage.cpp"

#include "Source/UI/Pages/PayloadPage.cpp"

#include "Source/UI/Pages/ModuleRunPage.cpp"

#include "Source/UI/Pages/ConsolePage.cpp"

#include "Source/Core/Auth/AuthHelpers.inc"

#include "Source/Dialogs/RegisterDialog.cpp"

#include "Source/Dialogs/LoginDialog.cpp"

#include "Source/UI/Pages/ChatPage.cpp"

#include "Source/UI/Pages/AccountPage.cpp"

#include "Source/UI/Pages/ModuleManagerPage.cpp"

#include "Source/UI/Pages/KernelInspectorPage.cpp"

#include "Source/UI/Pages/KernelResearchPage.cpp"

#include "Source/UI/Pages/NetworkPage.cpp"

#include "Source/UI/Pages/HookLabPage.cpp"

#include "Source/UI/Pages/SnapshotLabPage.cpp"

#include "Source/UI/Pages/SettingsPage.cpp"

#include "Source/UI/Pages/VisualPage.cpp"

#include "Source/UI/Pages/HotKeysPage.cpp"

QWidget *CreatePageBody(int Index, AegisNT::DynamicIsland &Island,
                        AegisNT::VisualModuleList *ModuleList = nullptr,
                        AegisNT::VisualModuleRegistry *VisualModules = nullptr) {
  // 页面工厂：按侧边栏索引创建对应页面实例。
  // 页面定义（标题/副标题/图标）见 Source/ZZKEEP0000550000ZZ/Pages/ZZKEEP0000550001ZZ.cpp，
  // 实际的页面类声明集中在 Source/ZZKEEP0000560000ZZ/Pages/ZZKEEP0000560001ZZ.h。
  switch (Index) {
  case 0:
    return CreateInformationPage();
  case 1:
    return CreateTaskPage();
  case 2:
    return CreateMonitorPage();
  case 3:
    return CreateRegistryPage();
  case 4:
    return CreateFilePage();
  case 5:
    return CreateWindowPage();
  case 6:
    return CreateDriverPage();
  case 7:
    return CreateMemoryPage();
  case 8:
    return CreateTablePage();
  case 9:
    return CreateCallbackPage();
  case 10:
    return CreatePayloadPage();
  case 11:
    return CreateModuleRunPage();
  case 12:
    return CreateModuleManagerPage();
  case 13:
    return CreateConsolePage();
  case 14:
    return CreateChatPage();
  case 15:
    return CreateSettingsPage();
  case 16:
    return CreateKernelInspectorPage();
  case 17:
    return CreateServiceManagerPage();
  case 18:
    return CreateNetworkControlPage();
  case 19:
    return CreateSnapshotLabPage();
  case 20:
    return CreateDiskPage();
  case 21:
    return CreateKernelResearchPage();
  case 22:
    return CreateHookLabPage();
  case 23:
    return CreateAccountPage();
  case 24:
    return CreateHotKeysPage();
  case 25:
    return AegisNT::CreateKernelDiagnosticsPage();
  case AegisNT::KVisualPageIndex:
    return CreateVisualPage(Island, ModuleList, VisualModules);
  case AegisNT::KDebugerPageIndex:
    return AegisNT::CreateDebugerPage();
  default:
    return nullptr;
  }
}

// 需要已验证账号会话的页面：Account 与 Chat。按注册表标题解析，
// 避免与 CreatePageBody 的索引硬编码重复。
static bool PageRequiresAccountSession(int Index) {
  const auto &Pages = AegisNT::PageDefinitions();
  if (Index < 0 || Index >= static_cast<int>(Pages.size()))
    return false;
  const QLatin1String Title(Pages[Index].Title);
  return Title == QLatin1String("Account") || Title == QLatin1String("Chat");
}

// 会话未通过验证（登录对话框 Skip、登出后关闭登录框）时，账号页与聊天页不可用。
static bool AccountPagesUnavailable() { return !Account.IsLoggedIn; }

static bool CanNavigateToPage(int Index) {
  const auto &Pages = AegisNT::PageDefinitions();
  if (Index < 0 || Index >= static_cast<int>(Pages.size()))
    return false;
  if (Index == AegisNT::KVisualPageIndex && !AegisNT::HasPremiumAccess())
    return false;
  return !AccountPagesUnavailable() || QLatin1String(Pages[Index].Title) != QLatin1String("Chat");
}

// 全局热键的 ZZKEEP0000570000ZZ 接收器。ZZKEEP0000570001ZZ 将消息投递到 ZZKEEP0000570002ZZ 线程，
// 由 Qt 原生事件过滤器截获，不依赖主窗口 HWND 的生命周期。
// AegisNTWindow 创建时登记自己的热键回调。
class AegisHotkeyFilter final : public QAbstractNativeEventFilter {
public:
  using Handler = std::function<bool(int HotkeyId)>;

  void SetHandler(Handler InHandler) { Callback = std::move(InHandler); }

  bool nativeEventFilter(const QByteArray &EventType, void *Message,
                         qintptr *Result) override {
    if (Message == nullptr ||
        (EventType != "windows_generic_MSG" &&
         EventType != "windows_dispatcher_MSG"))
      return false;
    MSG *NativeMessage = static_cast<MSG *>(Message);
    if (NativeMessage->message == WM_HOTKEY && Callback &&
        Callback(static_cast<int>(NativeMessage->wParam))) {
      if (Result != nullptr)
        *Result = 0;
      return true;
    }
    return false;
  }

private:
  Handler Callback;
};

static AegisHotkeyFilter G_HotkeyFilter;

// 把 ZZKEEP0000580000ZZ::Key 转成 ZZKEEP0000580001ZZ 虚拟键码（ZZKEEP0000580002ZZ 需要 VK_*）。
// 不能直接拿 ZZKEEP0000590000ZZ 键码当 VK 用：ASCII 可见字符段两者恰好一致（Key_A=0x41=ZZKEEP0000590001ZZ），
// 但 ZZKEEP0000600000ZZ 的功能键/导航键放在私有段 0x01000000+（Key_F1=0x01000030 而 ZZKEEP0000600001ZZ=0x70，
// Key_Escape=0x01000000 而 ZZKEEP0000610000ZZ=0x1B），必须查表转换。
// 返回 0 表示该键不支持做全局热键。
static UINT QtKeyToVirtualKey(int QtKey) {
  // ASCII 可见字符与数字/字母段：ZZKEEP0000620000ZZ 与 ZZKEEP0000620001ZZ 完全一致。
  if (QtKey >= Qt::Key_A && QtKey <= Qt::Key_Z)
    return static_cast<UINT>(QtKey); // VK_A..VK_Z == 'A'..'Z'
  if (QtKey >= Qt::Key_0 && QtKey <= Qt::Key_9)
    return static_cast<UINT>(QtKey); // VK_0..VK_9 == '0'..'9'

  switch (QtKey) {
  case Qt::Key_Space:      return VK_SPACE;
  case Qt::Key_Tab:        return VK_TAB;
  case Qt::Key_Backtab:    return VK_TAB;
  case Qt::Key_Return:     return VK_RETURN;
  case Qt::Key_Enter:      return VK_RETURN;
  case Qt::Key_Escape:     return VK_ESCAPE;
  case Qt::Key_Backspace:  return VK_BACK;
  case Qt::Key_Delete:     return VK_DELETE;
  case Qt::Key_Insert:     return VK_INSERT;
  case Qt::Key_Home:       return VK_HOME;
  case Qt::Key_End:        return VK_END;
  case Qt::Key_PageUp:     return VK_PRIOR;
  case Qt::Key_PageDown:   return VK_NEXT;
  case Qt::Key_Left:       return VK_LEFT;
  case Qt::Key_Right:      return VK_RIGHT;
  case Qt::Key_Up:         return VK_UP;
  case Qt::Key_Down:       return VK_DOWN;
  case Qt::Key_Print:      return VK_SNAPSHOT;
  case Qt::Key_Pause:      return VK_PAUSE;
  case Qt::Key_CapsLock:   return VK_CAPITAL;
  case Qt::Key_NumLock:    return VK_NUMLOCK;
  case Qt::Key_ScrollLock: return VK_SCROLL;
  default:
    break;
  }

  // 标点与符号段：ZZKEEP0000630000ZZ 用 ASCII 码，ZZKEEP0000630001ZZ 用 VK_OEM_*，需要显式对应。
  switch (QtKey) {
  case Qt::Key_QuoteLeft:  return VK_OEM_3;     // `
  case Qt::Key_Minus:      return VK_OEM_MINUS; // -
  case Qt::Key_Equal:      return VK_OEM_PLUS;  // =
  case Qt::Key_BracketLeft:  return VK_OEM_4;   // [
  case Qt::Key_BracketRight: return VK_OEM_6;   // ]
  case Qt::Key_Backslash:  return VK_OEM_5;     // 反斜杠
  case Qt::Key_Semicolon:  return VK_OEM_1;     // ;
  case Qt::Key_Apostrophe: return VK_OEM_7;     // '
  case Qt::Key_Comma:      return VK_OEM_COMMA; // ,
  case Qt::Key_Period:     return VK_OEM_PERIOD;// .
  case Qt::Key_Slash:      return VK_OEM_2;     // /
  default:
    break;
  }

  // 功能键 F1..F24：Qt 0x01000030+n 对应 VK_F1+n。
  if (QtKey >= Qt::Key_F1 && QtKey <= Qt::Key_F24)
    return static_cast<UINT>(VK_F1 + (QtKey - Qt::Key_F1));

  // 小键盘数字与常见小键盘运算键。
  if (QtKey >= Qt::Key_0 && QtKey <= Qt::Key_9)
    return static_cast<UINT>(QtKey);

  return 0; // 不支持
}

class WindowHotkeys {
protected:
  // ---- 全局热键（ZZKEEP0000640000ZZ + ZZKEEP0000640001ZZ 原生事件过滤） ----
  struct HotkeyBinding {
    bool Registered = false;
    UINT VirtualKey = 0;
    UINT Modifiers = 0;
  };

  QString ApplyToggleHotkey() { return ApplyWindowHotkey(false); }
  QString ApplyChatHotkey() { return ApplyWindowHotkey(true); }

  // 两种窗口共用解析/注册逻辑，各自保存注册状态和启用配置。
  QString ApplyWindowHotkey(bool ForChat) {
    auto &Binding = ForChat ? ChatHotkey : ToggleHotkey;
    const int Id = ForChat ? KChatHotkeyId : KToggleHotkeyId;
    if (!(ForChat ? IsChatHotkeyEnabled() : IsToggleHotkeyEnabled())) {
      UnregisterWindowHotkey(ForChat);
      return {};
    }

    const QString Sequence = ConfigurationValue("Application", ForChat ? "HotkeyChat" : "HotkeyToggle", "")
                                 .toString()
                                 .trimmed();
    if (Sequence.isEmpty()) {
      UnregisterWindowHotkey(ForChat);
      return {};
    }

    const QKeySequence Key(Sequence, QKeySequence::PortableText);
    if (Key.isEmpty() || Key.count() != 1)
      return QStringLiteral("Global hotkey must contain exactly one key combination.");

    // Qt 功能键包含 0x01000000，不能用 0x00FFFFFF 截取键码。
    const QKeyCombination Combination = Key[0];
    const UINT Vk = QtKeyToVirtualKey(static_cast<int>(Combination.key()));
    if (Vk == 0)
      return QString("Hotkey %1 cannot be used as a global shortcut.")
          .arg(Sequence);

    const Qt::KeyboardModifiers KeyModifiers = Combination.keyboardModifiers();
    UINT Modifiers = 0;
    if (KeyModifiers.testFlag(Qt::ControlModifier))
      Modifiers |= MOD_CONTROL;
    if (KeyModifiers.testFlag(Qt::AltModifier))
      Modifiers |= MOD_ALT;
    if (KeyModifiers.testFlag(Qt::ShiftModifier))
      Modifiers |= MOD_SHIFT;
    if (KeyModifiers.testFlag(Qt::MetaModifier))
      Modifiers |= MOD_WIN;
    if (Modifiers == 0) {
      // 无修饰键的单键做全局热键会抢占正常输入，拒绝并告知。
      return QStringLiteral("Global hotkey needs at least one modifier "
                            "(Ctrl / Alt / Shift / Win).");
    }

    const auto &Other = ForChat ? ToggleHotkey : ChatHotkey;
    if (Other.Registered && Other.VirtualKey == Vk && Other.Modifiers == Modifiers)
      return QStringLiteral("The Chat and main window hotkeys must be different.");

    if (Binding.Registered && Binding.VirtualKey == Vk && Binding.Modifiers == Modifiers)
      return {};

    // Invalid input must not disable the last working wake shortcut. Only
    // release it after validation, and restore it if ZZKEEP0000660000ZZ rejects the new
    // combination (for example because another application owns it).
    const HotkeyBinding Previous = Binding;
    UnregisterWindowHotkey(ForChat);

    // 绑定 ZZKEEP0000680000ZZ 线程，窗口隐藏或原生句柄重建后仍能收到 ZZKEEP0000680001ZZ。
    if (::RegisterHotKey(nullptr, Id, Modifiers | MOD_NOREPEAT, Vk)) {
      Binding = {true, Vk, Modifiers};
      qInfo(ForChat ? "AegisNT: chat hotkey registered: %s" : "AegisNT: toggle hotkey registered: %s",
            Sequence.toUtf8().constData());
      return {};
    }

    const DWORD Error = ::GetLastError();
    if (Previous.Registered) {
      if (::RegisterHotKey(nullptr, Id, Previous.Modifiers | MOD_NOREPEAT,
                           Previous.VirtualKey)) {
        Binding = Previous;
      } else {
        AppendConsoleOutput(QString("[!] Hotkey: could not restore the previous %1 shortcut (Windows error %2).\n")
                                .arg(ForChat ? "Chat" : "main window")
                                .arg(::GetLastError()));
      }
    }
    if (Error == ERROR_HOTKEY_ALREADY_REGISTERED)
      return QString(ForChat ? "Chat hotkey %1 is already in use by another program."
                             : "Toggle hotkey %1 is already in use by another program.")
          .arg(Sequence);
    return QString(ForChat ? "Failed to register Chat hotkey %1 (Windows error %2)."
                           : "Failed to register toggle hotkey %1 (Windows error %2).")
        .arg(Sequence).arg(Error);
  }

  void UnregisterToggleHotkey() { UnregisterWindowHotkey(false); }
  void UnregisterChatHotkey() { UnregisterWindowHotkey(true); }

  void UnregisterWindowHotkey(bool ForChat) {
    auto &Binding = ForChat ? ChatHotkey : ToggleHotkey;
    if (!Binding.Registered)
      return;
    ::UnregisterHotKey(nullptr, ForChat ? KChatHotkeyId : KToggleHotkeyId);
    Binding = {};
  }

  static constexpr int KToggleHotkeyId = 0xA17E;
  static constexpr int KChatHotkeyId = 0xA17F;

  HotkeyBinding ToggleHotkey;
  HotkeyBinding ChatHotkey;
};

class AegisNTWindow final : public QWidget, private WindowHotkeys {
public:
  explicit AegisNTWindow(bool LauncherManagesLogin = false,
                        AegisNT::VisualModuleList *ModuleList = nullptr,
                        AegisNT::VisualModuleRegistry *VisualModules = nullptr)
      : LauncherManagesLogin(LauncherManagesLogin), ModuleList(ModuleList),
        VisualModules(VisualModules) {
    // 在创建 HWND 前启用 alpha；透明像素必须交由桌面合成器处理。
    setAttribute(Qt::WA_TranslucentBackground);
    setAttribute(Qt::WA_DontCreateNativeAncestors);
    // 无边框窗口：通过 QWK 窗口代理接管系统标题栏，自绘标题栏实现拖动/缩放。
    WindowAgent = new QWK::WidgetWindowAgent(this);
    WindowAgent->setup(this);
    setWindowTitle("AegisNT");
    setProperty("WorkspaceRenderer", QStringLiteral("Qt"));
    setMinimumSize(900, 620);
    const QIcon Icon = ApplicationIcon();
    if (!Icon.isNull())
      qApp->setWindowIcon(Icon);
    setWindowIcon(Icon.isNull() ? style()->standardIcon(QStyle::SP_ComputerIcon)
                                : Icon);
    // 页面容器与加载标记：页面按需懒加载，切到对应标签时才首次实例化。
    PageContainers.resize(AegisNT::PageDefinitions().size());
    PageLoaded.resize(AegisNT::PageDefinitions().size(), false);

    // 整体布局：顶部自绘标题栏 + 中部（左侧边栏 + 右侧内容栈）。
    auto *Root = new QVBoxLayout(this);
    Root->setContentsMargins(0, 0, 0, 0);
    Root->setSpacing(0);
    Root->addWidget(CreateTitleBar());
    auto *Body = new QWidget;
    Body->setObjectName("WindowBody");
    auto *BodyLayout = new QHBoxLayout(Body);
    BodyLayout->setContentsMargins(0, 0, 0, 0);
    BodyLayout->setSpacing(0);
    BodyLayout->addWidget(CreateSidebar());
    BodyLayout->addWidget(CreateContent(), 1);
    Root->addWidget(Body, 1);

    ApplyConfiguredAppearance(this);
    SetupTrayIcon();
    connect(&Island, &AegisNT::DynamicIsland::EnabledChanged, this, [](bool Enabled) {
      if (AegisNT::HasPremiumAccess() &&
          ConfigurationValue("Visual", "DynamicIsland", false).toBool() != Enabled)
        SetConfigurationValue("Visual", "DynamicIsland", Enabled);
    });
    connect(&Island, &AegisNT::DynamicIsland::RenderFailed, this, [this] {
      ShowWarningNotice(this, TranslateText("Dynamic Island"),
                        TranslateText("Could not render the desktop overlay with DirectX 11."));
    });
    Island.SetOptions(AegisNT::IslandOptions::FromJson(
        ConfigurationSection("Visual").value("IslandAppearance").toObject()));
    Island.SetEnabled(ConfigurationValue("Visual", "DynamicIsland", false).toBool());
    // 两个独立全局热键：主窗口切换显隐，Chat 打开/还原现有窗口。
    G_HotkeyFilter.SetHandler([this](int HotkeyId) {
      if (HotkeyId == KToggleHotkeyId && ToggleHotkey.Registered) {
        ToggleWindowVisibility();
        return true;
      }
      if (HotkeyId == KChatHotkeyId && ChatHotkey.Registered) {
        if (AccountPagesUnavailable())
          ShowTrayMessage(TranslateText("Sign in to open Chat."));
        else
          OpenChatWindow(this);
        return true;
      }
      return false;
    });
    qApp->installNativeEventFilter(&G_HotkeyFilter);
    const QString HotkeyError = ApplyToggleHotkey();
    if (!HotkeyError.isEmpty()) {
      AppendConsoleOutput("[!] Hotkey: " + HotkeyError + "\n");
      ShowTrayMessage(HotkeyError);
    }
    G_HotkeyReapplier = [this] { return ApplyToggleHotkey(); };
    const QString ChatHotkeyError = ApplyChatHotkey();
    if (!ChatHotkeyError.isEmpty()) {
      AppendConsoleOutput("[!] Hotkey: " + ChatHotkeyError + "\n");
      ShowTrayMessage(ChatHotkeyError);
    }
    G_ChatHotkeyReapplier = [this] { return ApplyChatHotkey(); };
    // 控制台前端：设置页通过该钩子显隐控制台窗口。
    AegisNT::Tui::G_ConsoleVisibilityApplier = [] {
      AegisNT::Tui::ApplyConsoleVisibilityFromConfig();
    };
    // 集成 TUI 跑在独立子进程里。关闭它只会结束子进程，主 GUI 继续运行。
    AegisNT::Tui::ApplyConsoleVisibilityFromConfig();
    // 访客可通过账号入口登录；聊天和账号数据仍依赖已验证会话。
    ApplyAccountPageAvailability();
    const QPointer<AegisNTWindow> WindowGuard(this);
    AegisNT::ApplicationContext().AccountSessionListeners.push_back(
        [WindowGuard]() -> bool {
          if (!WindowGuard)
            return false;
          WindowGuard->ApplyAccountPageAvailability();
          return true;
        });
    QTimer::singleShot(0, this, [this] {
      SelectPage(0, false);
      PageStack->setAnimationEnabled(false);
      RequestRuntimeStartup(this);
    });
  }

  std::function<void()> UseImGui;
  AegisNT::DynamicIsland &DesktopIsland() { return Island; }

  ~AegisNTWindow() override {
    G_TrayNotifier = nullptr;
    UnregisterToggleHotkey();
    UnregisterChatHotkey();
    G_HotkeyReapplier = nullptr;
    G_ChatHotkeyReapplier = nullptr;
    AegisNT::Tui::G_ConsoleVisibilityApplier = nullptr;
    qApp->removeNativeEventFilter(&G_HotkeyFilter);
    G_HotkeyFilter.SetHandler(nullptr);
    if (TrayIcon) {
      TrayIcon->hide();
      TrayIcon->deleteLater();
      TrayIcon = nullptr;
    }
  }

  void PrepareForRuntimeShutdown() {
    // 在所属页面仍存活时停止常驻事件流。
    // 运行时会先汇合这些停止/查询工作线程，再释放驱动。
    for (QWidget *Page : findChildren<QWidget *>()) {
      if (auto *Monitor = dynamic_cast<MonitorManagerPage *>(Page))
        Monitor->StopBackgroundServicesForExit();
    }
  }

  // 隐藏到托盘（关闭按钮、托盘菜单 Hide、全局热键共用）。
  void HideToTray() {
    if (AegisNT::HideOrMinimize(this, TrayIcon))
      ShowTrayMessage("AegisNT is still running in the tray.");
  }

  // 从托盘/最小化状态唤起窗口（托盘菜单、双击托盘、第二实例、全局热键共用）。
  void RestoreFromTray() {
    AllowWindowClose = false;
    showNormal();
    raise();
    activateWindow();
  }

  // 全局热键的显隐切换：已显示则隐藏到托盘，否则唤起。
  void ToggleWindowVisibility() {
    if (isVisible() && !isMinimized())
      HideToTray();
    else
      RestoreFromTray();
  }

  // 登出时离开受限页面，保留账号登录入口。
  void ApplyAccountPageAvailability() {
    if (!NavigationPanelWidget)
      return;
    const auto &Pages = AegisNT::PageDefinitions();
    for (int Index = 0; Index < static_cast<int>(Pages.size()); ++Index) {
      if (!PageRequiresAccountSession(Index) && Index != AegisNT::KVisualPageIndex)
        continue;
      NavigationWidget *Item =
          NavigationPanelWidget->widget(QString::number(Index));
      if (Item) {
        Item->setEnabled(CanNavigateToPage(Index));
        if (Index == AegisNT::KVisualPageIndex)
          Item->setToolTip(AegisNT::HasPremiumAccess() ? QString() :
                          TranslateText("Visual features require Premium edition."));
      }
    }
    if (!CanNavigateToPage(PageStack->currentIndex()))
      SelectPage(0, false, true);
  }

protected:
  void showEvent(QShowEvent *Event) override {
    QWidget::showEvent(Event);
    ScheduleBackdropRefresh(this);
  }

  void closeEvent(QCloseEvent *Event) override {
    // 关闭按钮 = 隐藏到托盘（托盘不可用时才真正退出）。
    if (!AllowWindowClose && AegisNT::TrayIconReady(TrayIcon)) {
      Event->ignore();
      HideToTray();
      return;
    }
    QWidget::closeEvent(Event);
  }

  void paintEvent(QPaintEvent *Event) override {
    QWidget::paintEvent(Event);
    // WA_NoSystemBackground 禁用了后备存储的自动擦除。先替换旧像素，
    // 再绘制壁纸与子控件；SourceOver 的透明填充无法清除上一帧的文字/页面。
    QPainter Painter(this);
    Painter.setCompositionMode(QPainter::CompositionMode_Source);
    Painter.fillRect(rect(), WindowBackdropFill(this));
    Painter.setCompositionMode(QPainter::CompositionMode_SourceOver);
    const int EffectiveMaterial = property("ThemeBackdropEffectiveMaterial").toInt();
    const bool Glass = EffectiveMaterial == 3;
    // 壁纸参数按配置代数缓存，避免每次绘制走 QJson 查找。
    const int Generation = CurrentConfigurationGeneration();
    const bool WallpaperConfigChanged = Generation != CachedWallpaperGeneration;
    bool WallpaperOpacityChanged = false;
    if (WallpaperConfigChanged) {
      CachedWallpaperGeneration = Generation;
      CachedWallpaperPathValue =
          ConfigurationValue("Theme", "WallpaperPath", "").toString();
      CachedWallpaperModeValue = std::clamp(
          ConfigurationValue("Theme", "WallpaperMode", 0).toInt(), 0, 3);
      const double Opacity =
          std::clamp(ConfigurationValue("Theme", "WallpaperOpacity",
                                        KDefaultThemeWallpaperOpacity)
                         .toInt(),
                     5, 100) /
          100.0;
      WallpaperOpacityChanged = !qFuzzyCompare(CachedWallpaperOpacityValue, Opacity);
      CachedWallpaperOpacityValue = Opacity;
    }
    const bool NeedsWallpaperCache =
        CachedWallpaperPath != CachedWallpaperPathValue ||
        CachedWallpaperMode != CachedWallpaperModeValue ||
        CachedWallpaperSize != size() ||
        !qFuzzyCompare(CachedWallpaperDpr, devicePixelRatioF());
    if (NeedsWallpaperCache)
      RebuildWallpaperCache(CachedWallpaperPathValue, CachedWallpaperModeValue);
    else if (WallpaperOpacityChanged || CachedGlassBackdropMaterial != EffectiveMaterial ||
             CachedGlassBaseColor != property("LiquidGlassBaseColor").value<QColor>() ||
             CachedGlassAccentColor != property("LiquidGlassAccentColor").value<QColor>() ||
             CachedGlassDarkMode != property("LiquidGlassDarkMode").toBool() ||
             CachedGlassNativeSupported != property("ThemeBackdropSupported").toBool())
      UpdateGlassWallpaper();
    if (auto *Backdrop = ThemeBackdrop::For(this))
      Backdrop->Paint(Painter);
    if (Glass) {
      if (!CachedGlassFilm.isNull())
        Painter.drawImage(QPointF(0, 0), CachedGlassFilm);
      else
        Painter.drawPixmap(0, 0, CachedGlassWallpaper);
      return;
    }
    if (WallpaperSource.isNull())
      return;

    Painter.setOpacity(CachedWallpaperOpacityValue);
    if (CachedWallpaperModeValue == 3)
      Painter.drawTiledPixmap(rect(), WallpaperSource);
    else if (!CachedWallpaper.isNull())
      Painter.drawPixmap(0, 0, CachedWallpaper);
  }

  void resizeEvent(QResizeEvent *Event) override {
    QWidget::resizeEvent(Event);
    CachedWallpaperSize = QSize();
  }

  void moveEvent(QMoveEvent *Event) override {
    QWidget::moveEvent(Event);
    // BackgroundMaterial 按配置代数缓存：移动窗口时每个 moveEvent
    // 都会到达这里，逐次 QJson 查找开销可观。
    const int Generation = CurrentConfigurationGeneration();
    if (Generation != CachedBackdropGeneration || CachedBackdropMaterial < 0) {
      CachedBackdropGeneration = Generation;
      CachedBackdropMaterial = std::clamp(
          ConfigurationValue("Theme", "BackgroundMaterial",
                             KDefaultThemeBackgroundMaterial).toInt(),
          0, 3);
    }
    if (CachedBackdropMaterial != 0)
      ScheduleBackdropRefresh(this);
  }

  void changeEvent(QEvent *Event) override {
    QWidget::changeEvent(Event);
    if (Event->type() == QEvent::WindowStateChange) {
      UpdateMaximizeButton();
      ScheduleBackdropRefresh(this);
      // 最小化保持普通最小化，不再自动隐藏到托盘；只有标题栏/系统菜单的
      // 关闭按钮（closeEvent）才隐藏到托盘。
    }
  }

private:
  QWidget *CreateTitleBar() {
    auto *TitleBar = new QFrame;
    TitleBar->setObjectName("TitleBar");
    const int NativeTitleBarHeight =
        std::max(32, WindowAgent->windowAttribute("title-bar-height").toInt());
    TitleBar->setFixedHeight(NativeTitleBarHeight);
    auto *Layout = new QHBoxLayout(TitleBar);
    Layout->setContentsMargins(0, 0, 0, 0);
    Layout->setSpacing(0);

    auto *IconButton = MakeTitleBarButton("TitleBarIcon", "System menu",
                                         NativeTitleBarHeight, TitleBar);
    IconButton->setIcon(windowIcon());
    auto *WindowTitle =
        MakeLabel(windowTitle(), 11, KTextPrimary, QFont::Normal);
    WindowTitle->setContentsMargins(2, 0, 12, 0);
    WindowTitle->setAlignment(Qt::AlignLeft | Qt::AlignVCenter);

    const auto CreateSystemButton =
        [NativeTitleBarHeight, TitleBar](const QString &ObjectName, QStyle::StandardPixmap Icon,
                               const QString &ToolTip) {
          auto *Button = MakeTitleBarButton(ObjectName, ToolTip,
                                            NativeTitleBarHeight, TitleBar);
          Button->setSystemIcon(Icon);
          return Button;
        };
    auto *MinimizeButton =
        CreateSystemButton("TitleBarMinimize", QStyle::SP_TitleBarMinButton, "Minimize");
    MaximizeButton =
        CreateSystemButton("TitleBarMaximize", QStyle::SP_TitleBarMaxButton, "Maximize");
    auto *CloseButton = CreateSystemButton("TitleBarClose", QStyle::SP_TitleBarCloseButton, "Close");

    Layout->addWidget(IconButton);
    Layout->addWidget(WindowTitle);
    Layout->addStretch();
    Layout->addWidget(MinimizeButton);
    Layout->addWidget(MaximizeButton);
    Layout->addWidget(CloseButton);

    WindowAgent->setTitleBar(TitleBar);
    WindowAgent->setSystemButton(QWK::WindowAgentBase::WindowIcon, IconButton);
    WindowAgent->setSystemButton(QWK::WindowAgentBase::Minimize,
                                 MinimizeButton);
    WindowAgent->setSystemButton(QWK::WindowAgentBase::Maximize,
                                 MaximizeButton);
    WindowAgent->setSystemButton(QWK::WindowAgentBase::Close, CloseButton);

    QObject::connect(
        IconButton, &QAbstractButton::clicked, this, [this, IconButton] {
          WindowAgent->showSystemMenu(
              IconButton->mapToGlobal(QPoint(0, IconButton->height())));
        });
    QObject::connect(MinimizeButton, &QAbstractButton::clicked, this,
                     &QWidget::showMinimized);
    QObject::connect(MaximizeButton, &QAbstractButton::clicked, this, [this] {
      isMaximized() ? showNormal() : showMaximized();
    });
    QObject::connect(CloseButton, &QAbstractButton::clicked, this, &QWidget::close);
    UpdateMaximizeButton();
    return TitleBar;
  }

  void UpdateMaximizeButton() {
    if (!MaximizeButton)
      return;
    const bool Maximized = isMaximized();
    MaximizeButton->setSystemIcon(Maximized ? QStyle::SP_TitleBarNormalButton
                                           : QStyle::SP_TitleBarMaxButton);
    MaximizeButton->setToolTip(Maximized ? "Restore" : "Maximize");
  }

  void RebuildWallpaperCache(const QString &Path, int Mode) {
    if (Path.isEmpty()) {
      WallpaperSource = QPixmap();
    } else if (CachedWallpaperPath != Path || WallpaperSource.isNull()) {
      QImageReader Reader(Path);
      Reader.setAutoTransform(true);
      Reader.setDecideFormatFromContent(true);
      QImage Image = Reader.read();
      if (Image.isNull())
        Image = LoadImageWithWic(Path);
      WallpaperSource =
          Image.isNull() ? QPixmap() : QPixmap::fromImage(Image);
    }
    CachedWallpaperPath = Path;
    CachedWallpaperMode = Mode;
    CachedWallpaperSize = size();
    CachedWallpaperDpr = devicePixelRatioF();
    CachedWallpaper = QPixmap();
    if (WallpaperSource.isNull() || Mode == 3 || size().isEmpty()) {
      UpdateGlassWallpaper();
      return;
    }
    const QSize DeviceSize = (QSizeF(size()) * CachedWallpaperDpr).toSize();
    if (Mode == 2) {
      CachedWallpaper = WallpaperSource.scaled(DeviceSize, Qt::IgnoreAspectRatio,
                                               Qt::SmoothTransformation);
      CachedWallpaper.setDevicePixelRatio(CachedWallpaperDpr);
    } else {
      const Qt::AspectRatioMode RatioMode =
          Mode == 1 ? Qt::KeepAspectRatio : Qt::KeepAspectRatioByExpanding;
      QPixmap Scaled =
          WallpaperSource.scaled(DeviceSize, RatioMode, Qt::SmoothTransformation);
      Scaled.setDevicePixelRatio(CachedWallpaperDpr);
      CachedWallpaper = QPixmap(DeviceSize);
      CachedWallpaper.setDevicePixelRatio(CachedWallpaperDpr);
      CachedWallpaper.fill(Qt::transparent);
      QPainter Painter(&CachedWallpaper);
      const QSizeF LogicalSize = Scaled.deviceIndependentSize();
      Painter.drawPixmap(QPointF((width() - LogicalSize.width()) / 2,
                                 (height() - LogicalSize.height()) / 2), Scaled);
    }
    UpdateGlassWallpaper();
  }

  void UpdateGlassWallpaper() {
    QPixmap Background;
    CachedGlassBackdropMaterial = property("ThemeBackdropEffectiveMaterial").toInt();
    CachedGlassBaseColor = property("LiquidGlassBaseColor").value<QColor>();
    CachedGlassAccentColor = property("LiquidGlassAccentColor").value<QColor>();
    CachedGlassDarkMode = property("LiquidGlassDarkMode").toBool();
    CachedGlassNativeSupported = property("ThemeBackdropSupported").toBool();
    const bool Glass = CachedGlassBackdropMaterial == 3;
    if ((Glass || !WallpaperSource.isNull()) && !size().isEmpty()) {
      const qreal Dpr = devicePixelRatioF();
      Background = QPixmap((QSizeF(size()) * Dpr).toSize());
      Background.setDevicePixelRatio(Dpr);
      Background.fill(Qt::transparent);
      QPainter Painter(&Background);
      if (Glass) {
        if (!property("ThemeBackdropSupported").toBool())
          Painter.fillRect(rect(), property("LiquidGlassBaseColor").value<QColor>());
        LiquidGlass::PaintBackdrop(Painter, rect(), property("LiquidGlassBaseColor").value<QColor>(),
                                   property("LiquidGlassAccentColor").value<QColor>(),
                                   property("LiquidGlassDarkMode").toBool());
      }
      Painter.setOpacity(CachedWallpaperOpacityValue);
      if (CachedWallpaperModeValue == 3)
        Painter.drawTiledPixmap(rect(), WallpaperSource);
      else if (!CachedWallpaper.isNull())
        Painter.drawPixmap(0, 0, CachedWallpaper);
    }
    CachedGlassWallpaper = Background;
    CachedGlassFilm = QImage();
    if (Glass && !WallpaperSource.isNull() && !CachedGlassWallpaper.isNull()) {
      LiquidGlass::LensParameters Lens;
      Lens.Size = size();
      Lens.Dpr = devicePixelRatioF();
      Lens.Radius = 10;
      Lens.Dark = CachedGlassDarkMode;
      Lens.Tint = Lens.Dark ? QColor(18, 19, 23, 20) : QColor(245, 245, 247, 20);
      Lens.Accent = CachedGlassAccentColor;
      CachedGlassFilm = LiquidGlass::RenderLens(Lens, CachedGlassWallpaper);
    }
    setProperty("LiquidGlassHasWallpaper", !WallpaperSource.isNull());
    setProperty("LiquidGlassWallpaper", Background);
    LiquidGlass::RefreshSurfaces(this);
  }

  QWidget *CreateSidebar() {
    auto *Sidebar = new LiquidGlassFrame;
    Sidebar->setObjectName("Sidebar");
    Sidebar->setFixedWidth(KSidebarWidth);
    auto *Layout = new QVBoxLayout(Sidebar);
    Layout->setContentsMargins(0, 0, 0, 0);
    Layout->setSpacing(0);

    NavigationPanelWidget = new NavigationPanel(Sidebar);
    NavigationPanelWidget->setFixedWidth(KSidebarWidth);
    // ZZKEEP0000690000ZZ places each expanded item inside the scroll layout's margins.
    // Supplying the full panel width clips its rounded right edge and hover.
    constexpr int NavigationInset = 12;
    // The transparent ZZKEEP0000710000ZZ frame still reserves one pixel on each side.
    const int NavigationItemWidth = KSidebarWidth - NavigationInset * 2 - 2;
    NavigationPanelWidget->setExpandWidth(NavigationItemWidth);
    if (auto *Scroll = NavigationPanelWidget->findChild<ScrollArea *>(
            QString(), Qt::FindDirectChildrenOnly)) {
      Scroll->setViewportMargins(0, 0, 0, 20);
      if (auto *Items = Scroll->widget())
        if (auto *ItemsLayout = Items->layout())
          ItemsLayout->setContentsMargins(NavigationInset, 0, NavigationInset, 0);
    }
    NavigationPanelWidget->setMenuButtonVisible(false);
    NavigationPanelWidget->setReturnButtonVisible(false);
    NavigationPanelWidget->setCollapsible(false);
    NavigationPanelWidget->setAcrylicEnabled(false);
    const auto AddPageItem = [this](int Index, const QString &ParentRoute = {}) {
      const auto &Page = AegisNT::PageDefinitions()[Index];
      const QString Route = QString::number(Index);
      NavigationPanelWidget->addItem(
          Route, CreateFluentIcon(Page.Icon), Page.Title,
          [this, Index] { SelectPage(Index); }, true,
          NavigationPanel::ItemPosition::SCROLL, Page.Title, ParentRoute);
    };

    for (int Index : {0, 1, 2, 3, 4, 5})
      AddPageItem(Index);

    NavigationPanelWidget->addItem(
        "kernel", CreateFluentIcon(Fluent::IconType::DEVELOPER_TOOLS),
        "Kernel", nullptr, false, NavigationPanel::ItemPosition::SCROLL,
        "Kernel");
    NavigationPanelWidget->addItem(
        "kernel-overview", CreateFluentIcon(Fluent::IconType::SEARCH),
        "Overview", nullptr, false, NavigationPanel::ItemPosition::SCROLL,
        "Overview", "kernel");
    for (int Index : {16, 21, 24, 25})
      AddPageItem(Index, "kernel-overview");

    NavigationPanelWidget->addItem(
        "kernel-execution",
        CreateFluentIcon(Fluent::IconType::DEVELOPER_TOOLS), "Execution",
        nullptr, false, NavigationPanel::ItemPosition::SCROLL, "Execution",
        "kernel");
    for (int Index : {6, 17, 18, 22, AegisNT::KDebugerPageIndex, 7, 8, 9})
      AddPageItem(Index, "kernel-execution");

    NavigationPanelWidget->addItem(
        "kernel-storage", CreateFluentIcon(Fluent::IconType::SAVE), "Storage",
        nullptr, false, NavigationPanel::ItemPosition::SCROLL, "Storage",
        "kernel");
    for (int Index : {19, 20})
      AddPageItem(Index, "kernel-storage");

    NavigationPanelWidget->addItem(
        "module", CreateFluentIcon(Fluent::IconType::LIBRARY), "Module",
        nullptr, false, NavigationPanel::ItemPosition::SCROLL, "Module");
    for (int Index : {10, 11, 12})
      AddPageItem(Index, "module");

    for (int Index : {13, 14, 23, AegisNT::KVisualPageIndex, 15})
      AddPageItem(Index);
    Layout->addWidget(NavigationPanelWidget, 1);
    NavigationPanelWidget->expand(false);
    return Sidebar;
  }

  QWidget *CreateContent() {
    auto *Content = new QWidget;
    Content->setObjectName("Content");
    auto *Layout = new QVBoxLayout(Content);
    Layout->setContentsMargins(24, 20, 24, 24);
    Layout->setSpacing(0);

    TitleLabelWidget = MakeLabel("", 22, KAccent, QFont::DemiBold);
    TitleLabelWidget->setFixedHeight(40);
    SubtitleLabelWidget = MakeLabel("", 11, KTextMuted);
    SubtitleLabelWidget->setFixedHeight(24);
    Layout->addWidget(TitleLabelWidget);
    Layout->addSpacing(4);
    Layout->addWidget(SubtitleLabelWidget);
    Layout->addSpacing(14);

    PageStack = new StackedWidget(nullptr, AnimationType::PopUp);
    PageStack->setAnimationEnabled(false);
    for (int Index = 0;
         Index < static_cast<int>(AegisNT::PageDefinitions().size()); ++Index) {
      auto *Container = new QWidget;
      Container->setProperty("LanguageWorkspacePage", true);
      auto *ContainerLayout = new QVBoxLayout(Container);
      ContainerLayout->setContentsMargins(0, 0, 0, 0);
      ContainerLayout->setSpacing(0);
      PageContainers[Index] = Container;
      PageStack->addWidget(Container, 0, 12);
    }
    PageStack->setCurrentIndex(0, false, 0, false);
    Layout->addWidget(PageStack, 1);
    return Content;
  }

  void SelectPage(int Index, bool Animate = true, bool Force = false) {
    // 切换侧边栏页面：懒加载目标页、同步标题/副标题并做运行时翻译，
    // 最后切换 QStackedWidget（首次加载不做动画，避免闪跳）。
    if (Index < 0 ||
        Index >= static_cast<int>(AegisNT::PageDefinitions().size()))
      return;
    if (!Force && PageLoaded[Index] && PageStack->currentIndex() == Index)
      return;
    if (Index == AegisNT::KVisualPageIndex && !AegisNT::HasPremiumAccess()) {
      ShowWarningNotice(this, "Premium edition",
                        "Visual features require Premium edition.");
      NavigationPanelWidget->setCurrentItem(QString::number(PageStack->currentIndex()));
      return;
    }
    if (!Force && PageRequiresAccountSession(Index) &&
        AccountPagesUnavailable()) {
      if (QLatin1String(AegisNT::PageDefinitions()[Index].Title) == QLatin1String("Account")) {
        RunLoginDialog(this, {});
      } else {
        ShowWarningNotice(this, "Account", "Sign in to open Chat.");
      }
      if (AccountPagesUnavailable()) {
        NavigationPanelWidget->setCurrentItem(QString::number(PageStack->currentIndex()));
        return;
      }
    }
    if (QString::fromLatin1(AegisNT::PageDefinitions()[Index].Title) == QLatin1String("Chat")) {
      // Chat 独立窗口复用同一会话，不把窗口放入主页面栈。
      OpenChatWindow(this);
      NavigationPanelWidget->setCurrentItem(QString::number(PageStack->currentIndex()));
      return;
    }
    Q_UNUSED(Animate);
    if (!EnsurePageLoaded(Index)) {
      NavigationPanelWidget->setCurrentItem(QString::number(PageStack->currentIndex()));
      ShowErrorNotice(this, TranslateText(AegisNT::PageDefinitions()[Index].Title),
                      TranslateText("Could not open this page."));
      return;
    }
    const QString Route = QString::number(Index);
    auto *Item = NavigationPanelWidget->widget(Route);
    if (!Item || !Item->property("isSelected").toBool())
      NavigationPanelWidget->setCurrentItem(Route);
    const auto &Page = AegisNT::PageDefinitions()[Index];
    AegisNT::SetLocalizedText(TitleLabelWidget, Page.Title);
    AegisNT::SetLocalizedText(SubtitleLabelWidget, Page.Subtitle);
    AegisNT::RevealWorkspacePage(PageContainers[Index], [this, Index] {
      PageStack->setCurrentIndex(Index, false, 0, false);
    });
    // 页面切换只更新内容，不重新设置窗口级 DWM 材质。
  }

  bool EnsurePageLoaded(int Index) {
    // 页面懒加载：首次访问时经 CreatePageBody 创建实例并挂入容器。
    if (Index == AegisNT::KVisualPageIndex && !AegisNT::HasPremiumAccess())
      return false;
    if (PageLoaded[Index])
      return true;
    QWidget *Body = CreatePageBody(Index, Island, ModuleList, VisualModules);
    if (!Body)
      return false;
    PageContainers[Index]->layout()->addWidget(Body);
    if (auto *Selector = Index == 15 ? Body->findChild<ComboBox *>("InterfaceRenderer") : nullptr) {
      // 临时后备保留已保存的 ImGui 首选项，而此
      // 页面必须反映实际拥有它的 Qt 窗口。
      const QSignalBlocker Block(Selector);
      Selector->setCurrentIndex(0);
      connect(Selector, &ComboBox::currentIndexChanged, this, [this](int Choice) {
        if (Choice == 1 && UseImGui) QTimer::singleShot(0, this, UseImGui);
      });
    }
    PageLoaded[Index] = true;
    return true;
  }

  void SetupTrayIcon() {
    // 托盘图标：注册页面发通知的全局钩子，提供 还原/隐藏/退出 菜单；
    // 关闭主窗口时若托盘可见则最小化到托盘而非退出。
    G_TrayNotifier = [this](const QString &Message) {
      ShowTrayMessage(Message);
    };
    TrayIcon = new QSystemTrayIcon(this);
    const QIcon Icon = windowIcon().isNull()
                           ? style()->standardIcon(QStyle::SP_ComputerIcon)
                           : windowIcon();
    TrayIcon->setIcon(Icon);
    TrayIcon->setToolTip("AegisNT");

    // Shell只通知托盘激活；让Qt在工作中突然弹出完整的流畅菜单。
    auto *TrayMenu = new RoundMenu("AegisNT", this);
    auto *RestoreAction = new QAction("Restore", TrayMenu);
    auto *HideAction = new QAction("Hide", TrayMenu);
    auto *ExitAction = new QAction("Exit", TrayMenu);
    TrayMenu->addAction(RestoreAction);
    TrayMenu->addAction(HideAction);
    TrayMenu->addSeparator();
    TrayMenu->addAction(ExitAction);

    ConnectMenuAction(RestoreAction, this, [this] { RestoreFromTray(); });
    ConnectMenuAction(HideAction, this, [this] { HideToTray(); });
    ConnectMenuAction(ExitAction, this, [this] {
      AllowWindowClose = true;
      RequestApplicationExit();
    });
    connect(TrayIcon, &QSystemTrayIcon::activated, this,
            [this, TrayMenu](QSystemTrayIcon::ActivationReason Reason) {
              if (Reason == QSystemTrayIcon::Context) {
                TrayMenu->exec(QCursor::pos(), false);
              } else if (Reason == QSystemTrayIcon::Trigger ||
                  Reason == QSystemTrayIcon::DoubleClick)
                RestoreFromTray();
            });

    AegisNT::ShowWorkspaceTray(TrayIcon);
  }

  void ShowTrayMessage(const QString &Message) {
    if (AegisNT::TrayIconReady(TrayIcon))
      TrayIcon->showMessage("AegisNT", Message, TrayIcon->icon(), 2000);
  }

  const bool LauncherManagesLogin;
  AegisNT::VisualModuleList *const ModuleList;
  AegisNT::VisualModuleRegistry *const VisualModules;

  NavigationPanel *NavigationPanelWidget = nullptr;
  AegisNT::DynamicIsland Island;
  QWK::WidgetWindowAgent *WindowAgent = nullptr;
  FluentTitleBarButton *MaximizeButton = nullptr;
  FluentLabelBase *TitleLabelWidget = nullptr;
  FluentLabelBase *SubtitleLabelWidget = nullptr;
  StackedWidget *PageStack = nullptr;
  std::vector<QWidget *> PageContainers;
  std::vector<bool> PageLoaded;
  QString CachedWallpaperPath;
  int CachedWallpaperMode = -1;
  QSize CachedWallpaperSize;
  qreal CachedWallpaperDpr = 0.0;
  QPixmap WallpaperSource;
  QPixmap CachedWallpaper;
  int CachedWallpaperGeneration = -1;
  int CachedGlassBackdropMaterial = -1;
  QPixmap CachedGlassWallpaper;
  QImage CachedGlassFilm;
  QColor CachedGlassBaseColor;
  QColor CachedGlassAccentColor;
  bool CachedGlassDarkMode = false;
  bool CachedGlassNativeSupported = false;
  QString CachedWallpaperPathValue;
  int CachedWallpaperModeValue = 0;
  double CachedWallpaperOpacityValue =
      KDefaultThemeWallpaperOpacity / 100.0;
  int CachedBackdropGeneration = -1;
  int CachedBackdropMaterial = -1;
  QSystemTrayIcon *TrayIcon = nullptr;
  bool AllowWindowClose = false;
};

// 所选渲染器拥有唯一的工作区。开启下一个事件循环
// 转动，以便控件永远不会在其输入处理程序中破坏自己的窗口。
class WorkspaceWindows final : public QObject, private WindowHotkeys {
public:
  explicit WorkspaceWindows(bool ManagedLogin)
      : Managed(ManagedLogin) {
    const QPointer<WorkspaceWindows> Guard(this);
    ModuleList.SetOptions(AegisNT::VisualModuleListOptions::FromJson(
        ConfigurationSection("Visual").value("ModuleListAppearance").toObject()));
    ModuleList.SetEnabled(
        ConfigurationValue("Visual", "ModuleList", false).toBool());
    // 覆盖模块持续为 Visual.Modules.<Id> = { Enabled, Appearance }。
    const auto LoadVisualModule = [](const QString &Id) {
      const QJsonObject Modules =
          ConfigurationSection("Visual").value("Modules").toObject();
      return Modules.value(Id).toObject();
    };
    const auto SaveVisualModule = [](const QString &Id,
                                     const QJsonObject &State) {
      QJsonObject Modules =
          ConfigurationSection("Visual").value("Modules").toObject();
      Modules.insert(Id, State);
      SetConfigurationValue("Visual", "Modules", Modules);
    };
    VisualModules =
        std::make_unique<AegisNT::VisualModuleRegistry>(LoadVisualModule,
                                                        SaveVisualModule);
    VisualModules->SetChangedCallback(
        [Guard] {
          if (Guard)
            Guard->QueueModuleListRefresh();
        });
    VisualModules->Load();
    AegisNT::RenderFonts::SetRendererSettingsCallback(
        [Guard](const AegisNT::RenderFonts::Options &Options) {
          if (!Guard)
            return;
          // 渲染器设置可能源自 ImGui 控件。推迟全部
          // 图形会发生变化，直到该帧返回到事件循环。
          QTimer::singleShot(0, Guard.data(), [Guard, Options] {
            if (Guard)
              Guard->ApplyRendererSettings(Options);
          });
        });
    AegisNT::ApplicationContext().AccountSessionListeners.push_back([Guard] {
      if (!Guard) return false;
      Guard->ReapplyVisualModuleAccess();
      Guard->ApplyPremiumAccess();
      return true;
    });  }
  ~WorkspaceWindows() override {
    AegisNT::RenderFonts::SetRendererSettingsCallback({});
    BindModuleListIsland(nullptr);
    ReleaseImGuiHotkeys();
  }

  bool ShowImGui(bool Login = false, bool RememberSelection = true) {
    if (!AegisNT::HasPremiumAccess()) {
      if (Fluent) {
        if (auto *Selector = Fluent->findChild<ComboBox *>("InterfaceRenderer")) {
          const QSignalBlocker Block(Selector);
          Selector->setCurrentIndex(0);
        }
        ShowWarningNotice(Fluent.get(), "Premium required",
                          "The ImGui interface requires Premium edition.");
      }
      ApplyPremiumAccess();
      return false;
    }
    if (Native) return true;
    AegisNT::WorkspaceActions Actions;
    Actions.CreatePage = [this](int Index, AegisNT::DynamicIsland &Island) {
      auto *Page = CreatePageBody(Index, Island, &ModuleList);
      if (Page) {
        if (auto *Opacity = Page->findChild<QSlider *>("SettingsOpacity"))
          connect(Opacity, &QSlider::valueChanged, this, [this](int Value) {
            if (Native) Native->setOpacity(Value / 100.0);
          });
        if (auto *Selector = Page->findChild<ComboBox *>("InterfaceRenderer")) {
          const QSignalBlocker Block(Selector);
          Selector->setCurrentIndex(1);
          connect(Selector, &ComboBox::currentIndexChanged, this, [this](int Choice) {
            if (Choice == 0) QTimer::singleShot(0, this, [this] { ShowQt(); });
          });
        }
      }
      return Page;
    };
    Actions.Version = KApplicationVersion;
    Actions.SetPerformancePolicy = [](const QString &PolicyKey) {
      return SetPerformancePolicy(PolicyKey);
    };
    Actions.SetPerformanceCpuCapacity = SetPerformanceCpuCapacity;
    Actions.ApplyConfiguredApplicationFont = [this] {
      ApplyConfiguredApplicationFont();
    };
    Actions.LanguageChanged = [this] {
      QueueModuleListRefresh(true);
    };
    Actions.ModuleListOverlay = &ModuleList;
    Actions.Connections = [] {
      QJsonArray Rows;
      for (const auto &R : CollectConnectionRows())
        Rows.append(QJsonObject{{"protocol", R.Protocol}, {"local", R.Local},
                                {"remote", R.Remote}, {"state", R.State},
                                {"pid", qint64(R.Pid)}, {"process", R.Process}});
      return Rows;
    };
    Actions.DiskProtection = []() -> QJsonArray {
      AEGISDISK_STATE_OUTPUT State{};
      if (!AegisDiskQueryState(&State))
        return {QJsonObject{{"error", QString("AegisDisk: %1").arg(GetLastError())}}};
      return {QJsonObject{{"disk", qint64(State.DiskNumber)}, {"partitionStyle", int(State.PartitionStyle)},
                          {"enabled", bool(State.Enabled)}, {"auditOnly", bool(State.AuditOnly)},
                          {"blockedWrites", QString::number(State.BlockedWriteCount)},
                          {"blockedLayouts", QString::number(State.BlockedLayoutIoctlCount)},
                          {"queuedEvents", qint64(State.PendingEventCount)}}};
    };
    Actions.Hotkeys = []() -> QJsonArray {
      const auto Data = std::make_unique<HOTKEY_ENUM_OUTPUT>();
      if (!EnumerateHotkeys(Data.get()))
        return {QJsonObject{{"error", QString("Enumeration failed (%1)").arg(G_LastAegisCoreError)}}};
      if (!Data->Count && !Data->TableAddress)
        return {QJsonObject{{"error", TranslateText("Hotkey table not located")}}};
      QJsonArray Rows;
      const auto Names = HotKeySnapshotProcessNames();
      for (ULONG I = 0; I < Data->Count && I < HOTKEY_MAX_ENTRIES; ++I) {
        const auto &E = Data->Entries[I];
        const auto It = Names.find(E.ProcessId);
        Rows.append(QJsonObject{{"pid", qint64(E.ProcessId)},
                                {"process", It == Names.end() ? QString() : It->second},
                                {"key", HotKeyFormat::VirtualKeyName(E.VirtualKey)},
                                {"modifiers", HotKeyFormat::ModifierName(E.Modifiers)},
                                {"flags", HotKeyFormat::FlagsName(E.Flags)}, {"id", qint64(E.Id)}});
      }
      return Rows;
    };
    Actions.CaptureSnapshot = [](QString &Message) {
      const auto Captured = SnapshotModel::CaptureSnapshotDocument();
      Message = Captured.Failures.join('\n');
      return SnapshotModel::DocumentJson(Captured.Document);
    };
    Actions.ParseSnapshot = [](const QByteArray &Bytes, QString &Error) {
      SnapshotModel::SnapshotDocument Parsed;
      return SnapshotModel::ParseDocument(Bytes, Parsed, Error)
          ? SnapshotModel::DocumentJson(Parsed) : QJsonObject{};
    };
    Actions.CompareSnapshots = [](const QJsonObject &Left, const QJsonObject &Right, QString &Message) {
      SnapshotModel::SnapshotDocument A, B;
      QJsonArray Rows;
      if (!SnapshotModel::ParseDocument(QJsonDocument(Left).toJson(), A, Message) ||
          !SnapshotModel::ParseDocument(QJsonDocument(Right).toJson(), B, Message))
        return Rows;
      const auto Diff = SnapshotModel::BuildDiff(A, B);
      Message = Diff.Warnings.join('\n');
      for (const auto *Category : {&Diff.Processes, &Diff.Drivers, &Diff.Callbacks})
        for (const auto &Row : *Category)
          Rows.append(QJsonObject{{"category", Row.Category}, {"state", Row.State},
                                  {"name", Row.PrimaryName}, {"summary", Row.Summary},
                                  {"before", Row.OldValue}, {"after", Row.NewValue}});
      for (auto It = Diff.CollectionDiffs.begin(); It != Diff.CollectionDiffs.end(); ++It)
        for (const auto *State : {"added", "removed", "modified"})
          for (const auto &Item : It.value().toObject().value(State).toArray()) {
            auto Row = Item.toObject();
            Row["category"] = It.key();
            Row["state"] = State;
            Rows.append(Row);
          }
      return Rows;
    };
    Actions.Save = [](QSize Size) {
      if (Size.isValid()) {
        SetConfigurationValueTransient("Application", "Width", Size.width());
        SetConfigurationValueTransient("Application", "Height", Size.height());
      }
      return SaveConfiguration();
    };
    for (const auto &Preset : BuiltInThemePresets())
      Actions.ThemePresets.append({QString::fromLatin1(Preset.Id), QString::fromLatin1(Preset.Label)});
    Actions.ConsoleSnapshot = ConsoleOutputSnapshot;
    Actions.ClearConsole = ClearConsoleOutput;
    Actions.UseQt = [this] { ShowQt(); };
    Actions.Started = [this] {
      RequestRuntimeStartup(this);
    };
    Actions.ApplyHotkey = [](bool ForChat) {
      const auto Error = ForChat ? ApplyRuntimeChatHotkeyConfiguration()
                                 : ApplyRuntimeHotkeyConfiguration();
      if (!Error.isEmpty())
        AppendConsoleOutput("[!] Hotkey: " + Error + "\n");
      return Error;
    };
    Actions.ServerAddress = AuthServerAddress;
    Actions.Logout = HandleLogout;
    Actions.SavedPassword = [] { return DecryptPassword(ConfigurationValue("Account", "Password", "").toString()); };
    Actions.PasswordChanged = [](const QString &Password) {
      if (ConfigurationValue("Account", "SaveCredentials", false).toBool())
        SetConfigurationValue("Account", "Password", EncryptPassword(Password));
    };
    Actions.Login = [](const QJsonObject &Data, const QString &User, const QString &Password, bool Remember, bool Auto) {
      HandleLoginSuccess(nullptr, Data, User, Password, Remember, Auto);
    };
    Actions.Configure = [this](const QString &Section, const QString &Key, const QJsonValue &Value) -> bool {
      const QJsonObject Previous = ConfigurationSection(Section);
      if (!AegisNT::HasPremiumAccess() &&
          (Section == "Visual" || (Section == "Application" &&
           Key == "InterfaceRenderer" && Value.toString() == "ImGui"))) {
        if (Native) Native->Notice(TranslateText(Section == "Visual"
            ? "Visual features require Premium edition."
            : "The ImGui interface requires Premium edition."));
        return false;
      }
      if (Section == "Theme" && (Key == "DarkMode" || Key == "Preset" || Key.endsWith("Color"))) {
        auto Theme = ConfigurationSection("Theme");
        if (Key == "DarkMode") SyncThemeDefaultsForMode(Theme, Value.toBool());
        else if (Key == "Preset") ApplyThemePreset(Theme, Value.toString(), Theme.value("DarkMode").toBool());
        else {
          Theme.insert("Preset", KCustomThemePreset);
          Theme.remove("ShaderPreset");
          if (Key == "PageBackgroundColor") Theme.insert("BackgroundColor", Value);
          if (Key == "CardSurfaceColor") Theme.insert("SurfaceColor", Value);
        }
        Configuration.insert("Theme", Theme);
      }
      if (Value.isUndefined()) {
        QJsonObject Updated = ConfigurationSection(Section);
        Updated.remove(Key);
        Configuration.insert(Section, Updated);
        if (!SaveConfiguration()) {
          Configuration.insert(Section, Previous);
          BumpConfigurationGeneration();
          return false;
        }
      } else {
        QJsonObject Updated = ConfigurationSection(Section);
        Updated.insert(Key, Value);
        Configuration.insert(Section, Updated);
        if (!SaveConfiguration()) {
          Configuration.insert(Section, Previous);
          BumpConfigurationGeneration();
          return false;
        }
      }
      if (Section == "Theme" &&
          (Key == "FontFamily" || Key == "FontScale")) {
        ApplyConfiguredApplicationFont();
        if (Native)
          Native->ApplyFontOptions(AegisNT::RenderFonts::ConfiguredOptions());
        if (Fluent)
          for (FluentLabelBase *Label : Fluent->findChildren<FluentLabelBase *>()) {
            const int BasePixelSize = Label->property("ThemeBasePixelSize").toInt();
            if (BasePixelSize > 0)
              Label->setStyleSheet(QStringLiteral("font-size: %1px;").arg(qRound(
                  BasePixelSize * ConfigurationValue("Theme", "FontScale", KDefaultThemeFontScale).toInt() / 100.0)));
          }
      }
      if (Section == "Theme" && Key == "ImGuiLogoFontFile" && Native)
        Native->ApplyFontOptions(AegisNT::RenderFonts::ConfiguredOptions());
      if (Section == "Theme" &&
          (Key == "ImGuiFontFile" || Key == "ImGuiLogoFontFile"))
        AegisNT::RenderFonts::NotifyRendererSettingsChanged();
      if (Section == "Application" && Key == "Language") {
        ApplyApplicationLanguage(Value.toString());
        QueueModuleListRefresh(true);
      }
      return true;
    };
    auto Next = std::make_unique<AegisNT::NlWorkspace>(std::move(Actions));
    if (!Next->Initialize(Login)) {
      if (Fluent) {
        if (auto *Selector = Fluent->findChild<ComboBox *>("InterfaceRenderer")) {
          const QSignalBlocker Block(Selector);
          Selector->setCurrentIndex(0);
        }
        ShowErrorNotice(Fluent.get(), "Interface", "DirectX 11 initialization failed.");
      } else {
        qCritical("AegisNT: could not initialize the ImGui DirectX 11 renderer");
      }
      return false;
    }
    const bool Switching = bool(Fluent);
    if (Fluent) {
      if (auto *Chat = AegisNT::Chat::ChatWindow::FindForOwner(Fluent.get())) delete Chat;
      Fluent->PrepareForRuntimeShutdown();
      Fluent.reset();
    }
    Native = std::move(Next);
    Native->SetModuleListRenderer(&ModuleList);
    BindModuleListIsland(&Native->DesktopIsland());
    Native->installEventFilter(this);
    SetupImGuiTray();
    if (Switching) Native->RequestPage(15);
    if (RememberSelection &&
        ConfigurationValue("Application", "InterfaceRenderer", "Qt") != "ImGui")
      SetConfigurationValue("Application", "InterfaceRenderer", "ImGui");
    G_HotkeyFilter.SetHandler([this](int Id) {
      if (!Native) return false;
      if (Id == KToggleHotkeyId && ToggleHotkey.Registered) {
        if (Native->isVisible() && Native->windowState() != Qt::WindowMinimized)
          AegisNT::HideOrMinimize(Native.get(), ImGuiTray.get());
        else Restore();
        return true;
      }
      if (Id == KChatHotkeyId && ChatHotkey.Registered) {
        Restore();
        if (Account.IsLoggedIn) Native->RequestPage(14);
        else Native->Notice(TranslateText("Sign in to open Chat."));
        return true;
      }
      return false;
    });
    qApp->installNativeEventFilter(&G_HotkeyFilter);
    G_HotkeyReapplier = [this] { return ApplyWindowHotkey(false); };
    G_ChatHotkeyReapplier = [this] { return ApplyWindowHotkey(true); };
    for (bool ForChat : {false,true}) {
      const auto Error = ApplyWindowHotkey(ForChat);
      if (!Error.isEmpty()) {
        AppendConsoleOutput("[!] Hotkey: " + Error + "\n");
        Native->Notice(Error);
      }
    }
    Native->show();
    return true;
  }

  bool ShowQt(bool RememberSelection = true) {
    if (Fluent) return true;
    const bool Switching = bool(Native);
    if (RememberSelection &&
        ConfigurationValue("Application", "InterfaceRenderer", "Qt") != "Qt")
      SetConfigurationValue("Application", "InterfaceRenderer", "Qt");
    if (Switching)
      ReleaseImGuiHotkeys();
    AegisNT::InstallFluentCompatibility(*qApp);
    ApplyConfiguredAppearance(nullptr);
    AegisNT::RenderFonts::ConfigureSharedWorkers(
        AegisNT::RenderFonts::ConfiguredOptions());
    Fluent = std::make_unique<AegisNTWindow>(Managed, &ModuleList,
                                             VisualModules.get());
    Fluent->UseImGui = [this] { ShowImGui(); };
    const auto Area = Fluent->screen()->availableGeometry().size();
    Fluent->resize(std::min(ConfigurationValue("Application","Width",1600).toInt(), std::max(900,Area.width()-40)),
                   std::min(ConfigurationValue("Application","Height",1000).toInt(), std::max(620,Area.height()-40)));
    Fluent->show();
    Native.reset();
    BindModuleListIsland(&Fluent->DesktopIsland());
    if (Switching) QTimer::singleShot(0, Fluent.get(), [this] {
      if (auto *Nav = Fluent->findChild<NavigationPanel *>()) Nav->widget("15")->click();
    });
    return true;
  }

  void Restore() {
    if (Fluent) Fluent->RestoreFromTray();
    if (Native) {
      Native->showNormal(); Native->raise(); Native->requestActivate();
    }
  }
  void PrepareForRuntimeShutdown() {
    if (Fluent) Fluent->PrepareForRuntimeShutdown();
    if (Native) { ReleaseImGuiHotkeys(); Native.reset(); }
  }
  AegisNT::NlWorkspace *ImGuiWindow() const { return Native.get(); }

private:
  void ApplyRendererSettings(const AegisNT::RenderFonts::Options &Options) {
    AegisNT::RenderFonts::ConfigureSharedWorkers(Options);
    if (Native) {
      Native->ApplyFontOptions(Options);
      return;
    }
    if (Fluent)
      Fluent->DesktopIsland().RefreshRenderer();
    ModuleList.RefreshRenderer();
  }
  void BindModuleListIsland(AegisNT::DynamicIsland *Island) {
    QObject::disconnect(ModuleListEnabledConnection);
    QObject::disconnect(ModuleListPlacementConnection);
    CurrentModuleListIsland = Island;
    if (Island) {
      ModuleListEnabledConnection = connect(
          Island, &AegisNT::DynamicIsland::EnabledChanged, this,
          [this](bool) { QueueModuleListRefresh(); });
      ModuleListPlacementConnection = connect(
          Island, &AegisNT::DynamicIsland::PlacementChanged, this,
          [this] { QueueModuleListRefresh(); });
    }
    QueueModuleListRefresh();
  }
  void QueueModuleListRefresh(bool ForceRendererRefresh = false) {
    ModuleListRendererRefreshQueued |= ForceRendererRefresh;
    if (ModuleListRefreshQueued)
      return;
    ModuleListRefreshQueued = true;
    const QPointer<WorkspaceWindows> Guard(this);
    QTimer::singleShot(0, this, [Guard] {
      if (!Guard)
        return;
      Guard->ModuleListRefreshQueued = false;
      QList<AegisNT::VisualModuleListEntry> Entries;
      const bool IslandActive = Guard->CurrentModuleListIsland &&
                                Guard->CurrentModuleListIsland->IsEnabled();
      if (IslandActive) {
        Entries.append({QStringLiteral("dynamic-island"),
                        TranslateText("Dynamic Island"),
                        TranslateText("On")});
      }
      int EnabledModules = 0;
      if (Guard->VisualModules) {
        Entries.append(Guard->VisualModules->Entries());
        EnabledModules = Guard->VisualModules->EnabledCount();
      }
      Guard->ModuleList.SetReservedTop(
          Guard->CurrentModuleListIsland
              ? Guard->CurrentModuleListIsland->ReservedTopForRightOverlay()
              : 0);
      if (Guard->ModuleList.ActiveEntries() != Entries)
        Guard->ModuleList.SetEntries(std::move(Entries));
      else if (Guard->ModuleListRendererRefreshQueued)
        Guard->ModuleList.RefreshRenderer();
      Guard->ModuleListRendererRefreshQueued = false;
      // 模块状态标签（窗口计数、防护状态）自行改变；
      // 在至少一个模块可见时进行轮询，以便列表保持最新状态。
      if (EnabledModules > 0 && Guard->ModuleList.IsRequestedEnabled())
        QTimer::singleShot(5000, Guard.data(), [Guard] {
          if (Guard)
            Guard->QueueModuleListRefresh();
        });
    });
  }
  void ReapplyVisualModuleAccess() {
    if (VisualModules)
      VisualModules->ReapplyAccess();
  }
  void ApplyPremiumAccess() {
    if (!Native || AegisNT::HasPremiumAccess()) return;
    // 立即在其输入/渲染路径中禁用 NL 交互，然后等待
    // 用于帐户回调和替换之前的任何控制器对话框。
    Native->update();
    if (PremiumFallbackQueued) return;
    PremiumFallbackQueued = true;
    QTimer::singleShot(0, this, [this] { CompletePremiumFallback(); });
  }
  void CompletePremiumFallback() {
    if (!Native || AegisNT::HasPremiumAccess()) {
      PremiumFallbackQueued = false;
      ClosingPremiumModal.clear();
      ClosingPremiumPopup.clear();
      return;
    }
    // Bridged dialogs are non-modal ZZKEEP0000840000ZZ controllers even when their
    // callers are inside exec(). Dismiss those as well as native ZZKEEP0000850000ZZ popups.
    const bool HadControllerDialog = Native->PageBridge()->HasModal();
    bool HasTransient = Native->PageBridge()->DismissTransientWindows();
    if (auto *Modal = QApplication::activeModalWidget()) {
      // Fluent dialogs may finish with a fade-out animation. Reject once so
      // polling cannot restart that animation before exec() has returned.
      if (ClosingPremiumModal.data() != Modal) {
        ClosingPremiumModal = Modal;
        if (auto *Dialog = qobject_cast<QDialog *>(Modal))
          Dialog->reject();
        else
          Modal->close();
      }
      HasTransient = true;
    } else
      ClosingPremiumModal.clear();
    if (auto *Popup = QApplication::activePopupWidget()) {
      if (ClosingPremiumPopup.data() != Popup) {
        ClosingPremiumPopup = Popup;
        Popup->close();
      }
      HasTransient = true;
    } else
      ClosingPremiumPopup.clear();
    if (HadControllerDialog || HasTransient || QThread::currentThread()->loopLevel() > 1) {
      QTimer::singleShot(25, this, [this] { CompletePremiumFallback(); });
      return;
    }
    PremiumFallbackQueued = false;
    ShowQt(false);
    ShowWarningNotice(Fluent.get(), "Premium required",
                      "The ImGui interface requires Premium edition.");
  }
  bool eventFilter(QObject *Object, QEvent *Event) override {
    if (Native && Object == Native.get() && Event->type() == QEvent::Close &&
        !Native->IsLoginRequired() && AegisNT::TrayIconReady(ImGuiTray.get())) {
      Event->ignore();
      Native->hide();
      return true;
    }
    return QObject::eventFilter(Object, Event);
  }
  void SetupImGuiTray() {
    G_TrayNotifier = [this](const QString &Message) {
      if (Native) Native->Notice(Message);
      if (Native && !Native->isVisible() && AegisNT::TrayIconReady(ImGuiTray.get()))
        ImGuiTray->showMessage("NEVERLOSE", Message);
    };
    ImGuiTrayMenu = std::make_unique<QMenu>();
    ImGuiTrayMenu->addAction(TranslateText("Restore"), this, [this] { Restore(); });
    ImGuiTrayMenu->addAction(TranslateText("Hide"), this, [this] {
      if (Native) AegisNT::HideOrMinimize(Native.get(), ImGuiTray.get());
    });
    ImGuiTrayMenu->addSeparator();
    ImGuiTrayMenu->addAction(TranslateText("Exit"), qApp,
                             [] { RequestApplicationExit(); });
    ImGuiTray = std::make_unique<QSystemTrayIcon>();
    ImGuiTray->setIcon(qApp->windowIcon().isNull() ? qApp->style()->standardIcon(QStyle::SP_ComputerIcon) : qApp->windowIcon());
    ImGuiTray->setToolTip("NEVERLOSE");
    ImGuiTray->setContextMenu(ImGuiTrayMenu.get());
    connect(ImGuiTray.get(), &QSystemTrayIcon::activated, this, [this](QSystemTrayIcon::ActivationReason Reason) {
      if (Reason == QSystemTrayIcon::Trigger || Reason == QSystemTrayIcon::DoubleClick) Restore();
    });
    AegisNT::ShowWorkspaceTray(ImGuiTray.get());
  }
  void ReleaseImGuiHotkeys() {
    if (!Native) return;
    G_HotkeyReapplier = nullptr;
    G_ChatHotkeyReapplier = nullptr;
    G_TrayNotifier = nullptr;
    ImGuiTray.reset(); ImGuiTrayMenu.reset();
    UnregisterToggleHotkey();
    UnregisterChatHotkey();
    qApp->removeNativeEventFilter(&G_HotkeyFilter);
    G_HotkeyFilter.SetHandler(nullptr);
  }
  const bool Managed;
  // Declared before both renderer windows so its native overlay remains valid
  // while either workspace is replaced.
  AegisNT::VisualModuleList ModuleList;
  // Desktop overlay modules shown on the Visual page; each owns one window.
  std::unique_ptr<AegisNT::VisualModuleRegistry> VisualModules;
  QPointer<AegisNT::DynamicIsland> CurrentModuleListIsland;
  QMetaObject::Connection ModuleListEnabledConnection;
  QMetaObject::Connection ModuleListPlacementConnection;
  bool ModuleListRefreshQueued = false;
  bool ModuleListRendererRefreshQueued = false;
  bool PremiumFallbackQueued = false;
  QPointer<QWidget> ClosingPremiumModal;
  QPointer<QWidget> ClosingPremiumPopup;
  std::unique_ptr<AegisNTWindow> Fluent;
  std::unique_ptr<AegisNT::NlWorkspace> Native;
  std::unique_ptr<QMenu> ImGuiTrayMenu;
  std::unique_ptr<QSystemTrayIcon> ImGuiTray;
};

} // 命名空间

// 单实例 IPC 通道名。第二个实例通过它把「唤起窗口」请求静默发给已运行实例，
// 不再弹「already running」提示框。
static const char *KSingleInstanceChannel = "AegisNT_SingleInstance_IPC";

// 大小写不敏感地匹配完整开关名（不做前缀匹配）。
// 必须在 QApplication 构造前调用：Qt 会移除自己认识的参数。
static bool HasCommandLineSwitch(int Argc, char *Argv[], const char *Name) {
  for (int Index = 1; Index < Argc; ++Index) {
    if (Argv[Index] != nullptr && lstrcmpiA(Argv[Index], Name) == 0)
      return true;
  }
  return false;
}

// 取带值开关的相邻参数（--name value）；不存在返回空串。
// 注入器侧以 b64: 前缀的 base64 编码传值，规避空格/引号问题。
static QString CommandLineValue(int Argc, char *Argv[], const char *Name) {
  for (int Index = 1; Index < Argc; ++Index) {
    if (Argv[Index] != nullptr && lstrcmpiA(Argv[Index], Name) == 0 &&
        Index + 1 < Argc && Argv[Index + 1] != nullptr) {
      const QByteArray Value(Argv[Index + 1]);
      if (Value.startsWith("b64:"))
        return QString::fromUtf8(QByteArray::fromBase64(Value.mid(4)));
      return QString::fromLocal8Bit(Value);
    }
  }
  return {};
}

#ifdef AEGIS_DLL_BUILD
namespace {

// 迟到凭据：注入器在应用已经启动之后才调用 AegisStartW 时，命令行在这里
// 被重新解析并补做登录（此前实现会直接丢弃，界面因此一直停在未登录）。
struct LateAuthRequest {
  QString User;
  QString Password;
  bool Guest = false;
};

LateAuthRequest ParseLateAuth(const wchar_t *CommandLine) {
  LateAuthRequest Request;
  if (!CommandLine || !*CommandLine)
    return Request;
  int Count = 0;
  LPWSTR *Args = CommandLineToArgvW(CommandLine, &Count);
  if (!Args)
    return Request;
  const auto Decode = [](const wchar_t *Value) -> QString {
    const QString Text = QString::fromWCharArray(Value);
    if (Text.startsWith(QLatin1String("b64:")))
      return QString::fromUtf8(QByteArray::fromBase64(Text.mid(4).toUtf8()));
    return Text;
  };
  for (int Index = 0; Index < Count; ++Index) {
    const QString Name = QString::fromWCharArray(Args[Index]);
    if (Index + 1 < Count) {
      if (Name.compare(QLatin1String("--auth-user"), Qt::CaseInsensitive) == 0) {
        Request.User = Decode(Args[Index + 1]);
        continue;
      }
      if (Name.compare(QLatin1String("--auth-pass"), Qt::CaseInsensitive) == 0) {
        Request.Password = Decode(Args[Index + 1]);
        continue;
      }
    }
    if (Name.compare(QLatin1String("--auth-guest"), Qt::CaseInsensitive) == 0)
      Request.Guest = true;
  }
  LocalFree(Args);
  return Request;
}

// 由 AegisStartW 在注入器的远程线程上调用：解析后立刻投递到 GUI 线程，
// 网络请求走异步 POST，不阻塞界面也不阻塞注入器。
void LateAuthBridge(const wchar_t *CommandLine) {
  const LateAuthRequest Request = ParseLateAuth(CommandLine);
  AegisDllHost::AppendInjectLog(L"late-auth user=%d pass=%d guest=%d",
                                Request.User.isEmpty() ? 0 : 1,
                                Request.Password.isEmpty() ? 0 : 1,
                                Request.Guest ? 1 : 0);
  if (Request.Guest || Request.User.isEmpty()) {
    QMetaObject::invokeMethod(
        qApp,
        [] {
          Account = {};
          AegisNT::NotifyAccountSessionChanged();
        },
        Qt::QueuedConnection);
    return;
  }
  QMetaObject::invokeMethod(
      qApp,
      [Request] {
        PostJsonRequest(
            "/Login",
            {{"UserName", Request.User},
             {"Password", Sha256Hex(Request.Password)}},
            qApp,
            [Request](const QJsonObject &Response, const QString &Error) {
              if (Error.isEmpty() && Response.value("success").toBool()) {
                HandleLoginSuccess(nullptr, Response.value("data").toObject(),
                                   Request.User, Request.Password,
                                   /*RememberMe*/ false, /*AutoLogin*/ false,
                                   /*PersistCredentials*/ false);
                AegisDllHost::AppendInjectLog(
                    L"late-auth.login=ok user=%ls",
                    Account.UserName.toStdWString().c_str());
              } else {
                const QString Reason =
                    Error.isEmpty() ? Response.value("message").toString()
                                    : Error;
                AegisDllHost::AppendInjectLog(
                    L"late-auth.login=failed reason=%ls",
                    Reason.toStdWString().c_str());
              }
            });
      },
      Qt::QueuedConnection);
}

}  // namespace
#endif  // ZZKEEP0000910000ZZ

// 确保 ZZKEEP0000920000ZZ 驱动服务已加载，供 --vmxon 使用。
// 先直接试（驱动可能已由 UI 扫描路径加载）；失败才触发模块扫描并显式加载，
// 避免无条件 ScanRuntimeModules 把 ./Drivers 下所有驱动都拉起来。
static bool EnsureRing0CoreLoaded(QString *Error) {
  AegisNTDriverTrace::Record("ensure-driver.begin");
  VT_STATUS_OUTPUT Probe{};
  if (QueryVtStatus(&Probe)) {
    AegisNTDriverTrace::Record("ensure-driver.existing-device");
    return true;   // 设备已可打开，驱动已在运行
  }

  AegisNT::ModuleService &Service = AegisNT::GlobalModuleService();
  AegisNTDriverTrace::Record("ensure-driver.module-scan.begin");
  Service.EnsureModulesScanned();
  AegisNTDriverTrace::Record("ensure-driver.module-scan.return");
  for (AegisNT::ModuleEntry &Driver : Service.GetDriverModules()) {
    if (QString::fromStdString(Driver.Name).compare(
            QLatin1String("Ring0Core"), Qt::CaseInsensitive) != 0)
      continue;
    if (Driver.Loaded) {
      AegisNTDriverTrace::Record("ensure-driver.service-already-loaded");
      return true;
    }
    AegisNTDriverTrace::Record("ensure-driver.load-service.begin");
    const bool Loaded = Service.SetDriverLoaded(Driver, true, Error);
    AegisNTDriverTrace::Record("ensure-driver.load-service.return", 0, Loaded,
                              Loaded ? 0 : GetLastError(), Driver.Loaded);
    if (!Loaded)
      return false;
    return Driver.Loaded;
  }
  if (Error)
    *Error = QStringLiteral("Ring0Core.sys not found in configured Drivers paths");
  return false;
}

// ============================================================
// 控制台前端（合并编译包含）
// ------------------------------------------------------------
// 必须在匿名命名空间关闭之后、main() 之前：这些实现要引用页面作用域
// 的符号（MonitorSharedState、HotKeyFormat 等）。不能放进匿名命名空间
// ——它们的命名空间 ZZKEEP0000930000ZZ::Tui 会变成 {anon}::ZZKEEP0000930001ZZ::Tui，与
// TuiCore.h 里的声明不一致。
// ============================================================
#include "Source/Tui/TuiWidgets.cpp"
#include "Source/Tui/TuiAsync.cpp"
#include "Source/Tui/TuiSync.cpp"
#include "Source/Tui/TuiConsole.cpp"
#include "Source/Tui/TuiSession.cpp"
#include "Source/Tui/TuiPagesInfo.cpp"
#include "Source/Tui/TuiPagesTask.cpp"
#include "Source/Tui/TuiPagesStorage.cpp"
#include "Source/Tui/TuiPagesKernel.cpp"
#include "Source/Tui/TuiPagesModules.cpp"
#include "Source/Tui/TuiPagesMisc.cpp"
#include "Source/Tui/TuiCore.cpp"

// 原进程入口改名为共享应用入口：EXE 与 DLL 两种形态走完全相同的启动路径
// （登录 -> 主窗口 -> 事件循环），DLL 侧由 ZZKEEP0000940000ZZ.cpp 调用。
int AegisApplicationMain(int Argc, char *Argv[]) {
  // 离线校验和往返转换使用与快照实验室相同的导入器，
  // 并在登录、单实例激活或任何驱动初始化之前退出。
  if (Argc >= 2 && QString::fromLocal8Bit(Argv[1]) == "--snapshot-verify") {
    QCoreApplication App(Argc, Argv);
    if (Argc < 3 || Argc > 4) { fprintf(stderr, "Usage: AegisNT --snapshot-verify input.json [roundtrip.json]\n"); return 2; }
    QFile Input(QString::fromLocal8Bit(Argv[2]));
    if (!Input.open(QIODevice::ReadOnly) || Input.size() > (128 << 20)) { fprintf(stderr, "Cannot read snapshot (128 MiB limit).\n"); return 2; }
    SnapshotModel::SnapshotDocument Document; QString Error;
    if (!SnapshotModel::ParseDocument(Input.readAll(), Document, Error)) { fprintf(stderr, "%s\n", Error.toUtf8().constData()); return 1; }
    if (Argc == 4) {
      QFile Output(QString::fromLocal8Bit(Argv[3])); const auto Bytes = SnapshotModel::SerializeDocument(Document);
      if (!Output.open(QIODevice::WriteOnly | QIODevice::NewOnly) || Output.write(Bytes) != Bytes.size()) { fprintf(stderr, "Cannot create round-trip output.\n"); return 2; }
    }
    printf("Snapshot schema %d valid; %zu processes, %zu drivers, %zu callbacks, %lld collections\n", Document.Meta.SchemaVersion,
        Document.Processes.size(), Document.Drivers.size(), Document.Callbacks.size(), static_cast<long long>(Document.Collections.size()));
    return 0;
  }
  // 控制台模式：--console 时只跑控制台前端，完全不创建窗口。
  const bool ConsoleOnly = HasCommandLineSwitch(Argc, Argv, "--console");
  const bool ConsoleChild = HasCommandLineSwitch(Argc, Argv, "--console-child");
  const bool VmRequested = HasCommandLineSwitch(Argc, Argv, "--vmxon");
  if (VmRequested) {
    if (!AegisNTDriverTrace::Initialize()) {
      fprintf(stderr, "Cannot commit VT startup diagnostic log (Win32 %lu).\n",
              AegisNTDriverTrace::Error());
      return 2;
    }
    AegisNTDriverTrace::Record("startup.main", 0, TRUE, 0, ConsoleOnly);
  }

  // 单实例：已在运行则静默唤起它（含双击关联文件等场景），本进程直接退出。
  // 不再弹「already running」提示框。
  if (!ConsoleChild) {
    QLocalSocket Probe;
    Probe.connectToServer(QLatin1String(KSingleInstanceChannel));
    if (Probe.waitForConnected(300)) {
      if (ConsoleOnly) {
        // 控制台模式无法与已运行实例共享状态：明确提示后退出。
        fprintf(stderr,
                "AegisNT is already running (single instance).\n"
                "Open Settings > Console in the running window to show its "
                "console.\n");
        return 2;
      }
      Probe.write("restore\n");
      Probe.flush();
      Probe.waitForBytesWritten(300);
      Probe.disconnectFromServer();
      return 0;
    }
  }

  if (ConsoleOnly)
    return AegisNT::Tui::RunConsoleMode(Argc, Argv);

  // 通过管道捕获 GUI 日志。交互式终端在子进程中拥有自己的
  // 控制台，无需隐藏控制台或重新绑定 CRT。

  // 只有显式 --vmxon 才启用 VT-x/ZZKEEP0000950000ZZ；缺省保持驱动空闲，不执行 ZZKEEP0000950001ZZ。
  QGuiApplication::setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
  QApplication Application(Argc, Argv);
  RuntimeShutdownGuard RuntimeCleanup([] { StopStandardIoCapture(); });
  Application.setApplicationName("AegisNT");
  Application.setApplicationDisplayName("AegisNT");
  Application.setOrganizationName("AegisNT");
  // The initial login dialog may close before the workspace is created.
  Application.setQuitOnLastWindowClosed(false);
  InitInjectLog();
  // 将受注入目标(模块)的 stdout/stderr 转发到控制台页。
  SetInjectLogSink([](const char *Data, size_t Len) {
    const QByteArray Bytes(Data, static_cast<int>(Len));
    QStringDecoder Decoder(QStringDecoder::Utf8, QStringConverter::Flag::Stateless);
    QString Result = Decoder.decode(Bytes);
    if (Decoder.hasError())
      Result = QString::fromLocal8Bit(Bytes);
    AppendConsoleOutput(Result);
  });
  StartStandardIoCapture();
  InstallQtMessageCapture();
  // 加载磁盘配置(Data/Config.json)，用于语言、窗口尺寸、主题等初始化。
  LoadConfiguration();
  // 启动不再信任持久化的登录态:主窗口创建必须先通过登录对话框 / 自动登录。
  // 仅回填用户名供登录框预填。
  Account = {};
  Account.UserName =
      ConfigurationValue("Account", "UserName", "").toString().trimmed();
  LoadLanguageResources();
  ActiveLanguage =
      ConfigurationValue("Application", "Language", "en_US").toString() ==
              "zh_CN"
          ? "zh_CN"
          : "en_US";
  ApplyApplicationLanguage(ActiveLanguage);
  const QString PerformanceStartupMessage =
      ApplyConfiguredPerformancePolicy();
  if (!PerformanceStartupMessage.isEmpty())
    AppendConsoleOutput("[!] Performance policy: " +
                        PerformanceStartupMessage + "\n");
  LanguageFilter = new RuntimeLanguageFilter(&Application);
  Application.installEventFilter(LanguageFilter);
  EnsureThemeConfiguration();
  AegisNT::RenderFonts::ConfigureSharedWorkers(
      AegisNT::RenderFonts::ConfiguredOptions());

  if (VmRequested) {
    AppendConsoleOutput("[*] VT startup stage log: " +
                        QString::fromStdWString(AegisNTDriverTrace::Path()) +
                        "\n");
    AegisNTDriverTrace::Record("gui.vmxon.begin");
    QString LoadError;
    if (!EnsureRing0CoreLoaded(&LoadError)) {
      AppendConsoleOutput("[!] --vmxon: Ring0Core unavailable: " + LoadError +
                          "\n");
    } else {
      VT_STATUS_OUTPUT VtStatus{};
      if (EnableVt(&VtStatus)) {
        AppendConsoleOutput(
            QString("[*] --vmxon: virtualization enabled on %1/%2 CPUs "
                    "(EPTP=0x%3).\n")
                .arg(VtStatus.ActiveCpuCount)
                .arg(VtStatus.CpuCount)
                .arg(VtStatus.EptPointer, 0, 16));
      } else {
        AppendConsoleOutput(
            QString("[!] --vmxon: VT/EPT enable failed (status 0x%1, "
                    "ActiveCpuCount=%2).\n")
                .arg(static_cast<uint>(VtStatus.LastStatus), 0, 16)
                .arg(VtStatus.ActiveCpuCount));
      }
    }
    AegisNTDriverTrace::Record("gui.vmxon.return");
  }

  // 注入凭据（--auth-user/--auth-pass/--auth-guest，来自注入器设置页）：
  // 跳过登录对话框，直接以注入的会话启动——guest 走受限模式，账号密码
  // 走真实 /Login（失败降级 guest，不弹窗不退出）。普通启动先使用 ZZKEEP0000990000ZZ
  // 登录；保存的 ImGui 偏好只有在服务端确认高级版后才恢复。
  //
  // --server 由注入器传入它自己实际使用的认证服务地址：注入器与 DLL 的
  // 配置文件可以位于不同目录，只有让 DLL 复用注入器的地址才能保证两边
  // 登录的是同一台服务器。
  const QString InjectedServer = CommandLineValue(Argc, Argv, "--server");
  if (!InjectedServer.isEmpty()) {
    AegisNT::ServerEndpoints::SetAddressOverride(InjectedServer);
    AppendConsoleOutput(QString("[*] Auth server: %1\n")
                            .arg(AegisNT::ServerEndpoints::LicenseAddress()));
#ifdef AEGIS_DLL_BUILD
    AegisDllHost::AppendInjectLog(L"auth.server=%ls",
                                  AegisNT::ServerEndpoints::LicenseAddress()
                                      .toStdWString()
                                      .c_str());
#endif
  }
  const QString InjectedUser = CommandLineValue(Argc, Argv, "--auth-user");
  QString InjectedPass = CommandLineValue(Argc, Argv, "--auth-pass");
  const bool InjectedGuest = HasCommandLineSwitch(Argc, Argv, "--auth-guest");
  const bool InjectedAuth =
      InjectedGuest || !InjectedUser.isEmpty() || !InjectedPass.isEmpty();
#ifdef AEGIS_DLL_BUILD
  // 凭据是否真的到达 DLL：只记录"有没有值"，不落盘任何凭据内容。
  AegisDllHost::AppendInjectLog(
      L"auth.args user=%d pass=%d guest=%d server-override=%d", 
      InjectedUser.isEmpty() ? 0 : 1, InjectedPass.isEmpty() ? 0 : 1,
      InjectedGuest ? 1 : 0, InjectedServer.isEmpty() ? 0 : 1);
#endif

  int Result = 0;
  {
    const bool PreferImGui = ConfigurationValue("Application", "InterfaceRenderer", "Qt") == "ImGui";
    if (InjectedAuth && (InjectedGuest || InjectedUser.isEmpty())) {
      // guest：与登录框 Skip 相同的受限语义（本地工具可用，Account/Chat 页禁用）。
      Account = {};
      AegisNT::NotifyAccountSessionChanged();
    } else if (InjectedAuth) {
      // 真实登录：凭据来自注入器，直接请求服务器校验；失败降级 guest。
      QJsonObject Response;
      QString Error;
      const bool NetworkOk = PostJsonRequestBlocking(
          "/Login",
          {{"UserName", InjectedUser}, {"Password", Sha256Hex(InjectedPass)}},
          6000, &Response, &Error);
      const bool ServerSuccess =
          NetworkOk && Response.value("success").toBool();
      if (ServerSuccess)
        HandleLoginSuccess(nullptr, Response.value("data").toObject(),
                           InjectedUser, InjectedPass,
                           /*RememberMe*/ false, /*AutoLogin*/ false,
                           /*PersistCredentials*/ false);
      if (!ServerSuccess || !Account.IsLoggedIn) {
        QString Reason = Error;
        if (Reason.isEmpty())
          Reason = Response.value("message").toString();
        if (Reason.isEmpty())
          Reason = "login rejected";
        Account = {};
        AegisNT::NotifyAccountSessionChanged();
        // 提示只含服务器消息/网络错误，绝不含密码。
        AppendConsoleOutput(QString("[!] Injected login failed (%1); "
                                    "continuing as guest.\n")
                                .arg(Reason));
#ifdef AEGIS_DLL_BUILD
        AegisDllHost::AppendInjectLog(
            L"auth.login=failed network-ok=%d server-success=%d reason=%ls",
            NetworkOk ? 1 : 0, ServerSuccess ? 1 : 0,
            Reason.toStdWString().c_str());
#endif
      } else {
        AppendConsoleOutput(QString("[*] Injected login succeeded: %1\n")
                                .arg(Account.UserName));
#ifdef AEGIS_DLL_BUILD
        AegisDllHost::AppendInjectLog(L"auth.login=ok user=%ls premium=%d",
                                      Account.UserName.toStdWString().c_str(),
                                      AegisNT::HasPremiumAccess() ? 1 : 0);
#endif
      }
    } else {
      AegisNT::InstallFluentCompatibility(Application);
      ApplyConfiguredAppearance(nullptr);
      if (!RunLoginFlow(nullptr)) return 0;
    }
    WorkspaceWindows Window(InjectedAuth);
    if (PreferImGui && AegisNT::HasPremiumAccess()) {
      if (!Window.ShowImGui(false, false)) {
        Window.ShowQt(false);
        ShowErrorNotice(nullptr, "Interface", "DirectX 11 initialization failed.");
      }
    } else {
      Window.ShowQt(false);
    }
#ifdef AEGIS_DLL_BUILD
    // 应用已进入可接收状态：此后到达的 AegisStartW 走迟到凭据通道，
    // 而不是被静默丢弃。
    AegisDllHost::SetLateArgsHandler(&LateAuthBridge);
    AegisDllHost::MarkApplicationRunning(true);
#endif
    Application.setQuitOnLastWindowClosed(true);
    // 单实例服务端：第二实例（如双击关联文件）连上来即唤起本窗口，
    // 静默处理，不弹任何提示。
    QLocalServer::removeServer(QLatin1String(KSingleInstanceChannel));
    QLocalServer InstanceServer;
    QObject::connect(&InstanceServer, &QLocalServer::newConnection, &Window,
                     [&InstanceServer, &Window] {
                       while (QLocalSocket *Client =
                                  InstanceServer.nextPendingConnection()) {
                         QObject::connect(Client, &QLocalSocket::disconnected,
                                          Client, &QLocalSocket::deleteLater);
                         Window.Restore();
                         Client->disconnectFromServer();
                       }
                     });
    InstanceServer.listen(QLatin1String(KSingleInstanceChannel));
    QObject::connect(&Application, &QCoreApplication::aboutToQuit, &Window,
                     [&Window] {
                       Window.PrepareForRuntimeShutdown();
                       CleanupRuntimeOnExit();
                     });
    Result = Application.exec();
    Window.PrepareForRuntimeShutdown();
    CleanupRuntimeOnExit();
  }

#ifdef AEGIS_DLL_BUILD
  // 事件循环已结束：撤销迟到凭据通道，随后由 AegisDllEntry 的引导线程
  // 完成模块卸载（DLL 文件不再被宿主进程占用）。
  AegisDllHost::ClearLateArgsHandler(&LateAuthBridge);
  AegisDllHost::MarkApplicationRunning(false);
#endif

  return Result;
}

#ifndef AEGIS_DLL_BUILD
// EXE 形态入口：qtmain(ZZKEEP0001010000ZZ) 垫片调用这里。DLL 形态下不编译 main，
// 由 AegisDllEntry.cpp 的引导线程/导出函数进入同一启动路径。
int main(int Argc, char *Argv[]) {
  return AegisApplicationMain(Argc, Argv);
}
#endif
