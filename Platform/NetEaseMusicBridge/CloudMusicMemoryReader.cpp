#include "CloudMusicMemoryReader.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <psapi.h>
#include <tlhelp32.h>
#include <winternl.h>

#include <QCryptographicHash>
#include <QFile>
#include <QTimer>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <cwchar>
#include <memory>
#include <optional>
#include <vector>

namespace AegisNT::Music {
namespace {

constexpr wchar_t kExecutable[] = L"cloudmusic.exe";
constexpr wchar_t kMainWindowClass[] = L"OrpheusBrowserHost";
constexpr wchar_t kLyricsWindowClass[] = L"DesktopLyrics";
constexpr wchar_t kMainModule[] = L"cloudmusic.exe";
constexpr wchar_t kPlayerModule[] = L"cloudmusic.dll";
constexpr wchar_t kCefModule[] = L"libcef.dll";
constexpr char kClientVersion[] = "3.1.44.205670";
constexpr char kMainHash[] =
    "498ece9d4350d3cba020cfe12d2ec143b6fbcb4c59d3c582defeb2ef9dcc800c";
constexpr char kPlayerHash[] =
    "f147c31d98608282ae15ac4d866c68f6f0214326646f533b56c99c437778cb35";
constexpr char kCefHash[] =
    "a2a441490a9600f7e06b8c4dc609354ff7214add445a55c8fa699760d264e210";

constexpr DWORD kAudioPlayerVtableRva = 0x1bee6b0;
constexpr DWORD kPositionRva = 0x2196268;
constexpr DWORD kRateRva = 0x2196270;
constexpr DWORD kPlaybackInfoHandlerRva = 0xf14e80;
constexpr DWORD kPlayedTimeHandlerRva = 0xf150d0;
constexpr DWORD kPlayProgressHandlerRva = 0xbca70;
constexpr DWORD kSeekHandlerRva = 0xbc5f0;
constexpr DWORD kPlayStateHandlerRva = 0xbc870;

constexpr int kPlayingIntervalMs = 4;
constexpr int kPausedIntervalMs = 16;
constexpr int kProbeIntervalMs = 1000;
constexpr int kTransientReadGraceMs = 100;
constexpr SIZE_T kObjectHeaderSize = 0xc0;
constexpr SIZE_T kObjectScanChunk = 1024 * 1024;
constexpr quint64 kMaximumScanBytes = 1024ull * 1024ull * 1024ull;
constexpr SIZE_T kMaximumPlayIdBytes = 4096;
constexpr double kMaximumPositionSeconds = 24.0 * 60.0 * 60.0;
constexpr double kSeekBackwardSeconds = 0.025;
constexpr double kIntraTransactionSlackSeconds = 0.1;

template <typename T> bool Read(HANDLE Process, quint64 Address, T &Value) {
  SIZE_T ReadSize = 0;
  return Address != 0 &&
      ReadProcessMemory(Process,
                        reinterpret_cast<const void *>(uintptr_t(Address)),
                        &Value, sizeof(Value), &ReadSize) &&
      ReadSize == sizeof(Value);
}

bool ReadBytes(HANDLE Process, quint64 Address, void *Buffer, SIZE_T Size) {
  SIZE_T ReadSize = 0;
  return Address != 0 && Buffer && Size != 0 &&
      ReadProcessMemory(Process,
                        reinterpret_cast<const void *>(uintptr_t(Address)),
                        Buffer, Size, &ReadSize) &&
      ReadSize == Size;
}

QString Sha256File(const QString &Path) {
  QFile File(Path);
  if (!File.open(QIODevice::ReadOnly)) return {};
  return QString::fromLatin1(
      QCryptographicHash::hash(File.readAll(), QCryptographicHash::Sha256)
          .toHex());
}

bool IsReadableProtection(DWORD Protection) {
  switch (Protection & 0xff) {
  case PAGE_READONLY:
  case PAGE_READWRITE:
  case PAGE_WRITECOPY:
  case PAGE_EXECUTE_READ:
  case PAGE_EXECUTE_READWRITE:
  case PAGE_EXECUTE_WRITECOPY:
    return true;
  default:
    return false;
  }
}

struct ModuleImage {
  quint64 Base = 0;
  DWORD Size = 0;
  QString Path;

  std::optional<quint64> Rva(DWORD Value) const {
    if (Value < Size) return Base + quint64(Value);
    return std::nullopt;
  }
};

struct PlayerObject {
  quint64 Address = 0;
  quint64 Vtable = 0;
  quint64 PlayIdPointer = 0;
  quint64 PlayIdLength = 0;
  quint64 PlayIdCapacity = 0;
  QString PlayId;
  QString TrackId;
};

struct RawSample {
  PlayerObject Object;
  double PositionSeconds = 0.0;
  double Rate = 1.0;
  qint64 SampleQpc = 0;
};

struct PreviousSample {
  quint64 ObjectAddress = 0;
  QString TrackId;
  QString PlayId;
  double PositionSeconds = 0.0;
  double Rate = 1.0;
  qint64 SampleQpc = 0;
};

bool SameObjectIdentity(const PlayerObject &Left,
                        const PlayerObject &Right) {
  return Left.Address == Right.Address && Left.Vtable == Right.Vtable &&
      Left.PlayId == Right.PlayId && Left.TrackId == Right.TrackId;
}

std::optional<QString> ExtractTrackId(const QString &PlayId) {
  const qsizetype Separator = PlayId.indexOf(QLatin1Char('_'));
  if (Separator <= 0 || Separator > 20) return std::nullopt;
  const QString Candidate = PlayId.left(Separator);
  for (const QChar Character : Candidate) {
    if (!Character.isDigit()) return std::nullopt;
  }
  return Candidate;
}

using NtQueryInformationProcessFn = LONG(NTAPI *)(
    HANDLE, ULONG, PVOID, ULONG, PULONG);
using K32GetModuleInformationFn = BOOL(WINAPI *)(
    HANDLE, HMODULE, MODULEINFO *, DWORD);

NtQueryInformationProcessFn NtQueryInformationProcessForCommandLine() {
  static const auto Function = []() -> NtQueryInformationProcessFn {
    const HMODULE Ntdll = GetModuleHandleW(L"ntdll.dll");
    return Ntdll ? reinterpret_cast<NtQueryInformationProcessFn>(
                       GetProcAddress(Ntdll, "NtQueryInformationProcess"))
                 : nullptr;
  }();
  return Function;
}

K32GetModuleInformationFn K32ModuleInformation() {
  static const auto Function = []() -> K32GetModuleInformationFn {
    const HMODULE Kernel = GetModuleHandleW(L"kernel32.dll");
    return Kernel ? reinterpret_cast<K32GetModuleInformationFn>(
                        GetProcAddress(Kernel, "K32GetModuleInformation"))
                  : nullptr;
  }();
  return Function;
}

QString QueryCommandLine(HANDLE Process) {
  const auto Query = NtQueryInformationProcessForCommandLine();
  if (!Query || !Process) return {};
  // ZZKEEP0002870000ZZ is information class 60.
  alignas(UNICODE_STRING) std::array<BYTE, 64 * 1024> Buffer{};
  ULONG ReturnLength = 0;
  const LONG Status =
      Query(Process, 60, Buffer.data(), ULONG(Buffer.size()), &ReturnLength);
  if (Status < 0 || ReturnLength < sizeof(UNICODE_STRING)) return {};
  const auto *Command =
      reinterpret_cast<const UNICODE_STRING *>(Buffer.data());
  if (!Command->Buffer || Command->Length == 0 ||
      Command->Length % sizeof(wchar_t) != 0 ||
      Command->Length > Buffer.size() - sizeof(UNICODE_STRING)) {
    return {};
  }
  return QString::fromWCharArray(
      Command->Buffer, int(Command->Length / sizeof(wchar_t)));
}

std::optional<quint64> LiveProcessCreationTime(HANDLE Process) {
  DWORD ExitCode = 0;
  FILETIME Created{}, Exited{}, Kernel{}, User{};
  if (!Process || !GetExitCodeProcess(Process, &ExitCode) ||
      ExitCode != STILL_ACTIVE ||
      !GetProcessTimes(Process, &Created, &Exited, &Kernel, &User)) {
    return std::nullopt;
  }
  return (quint64(Created.dwHighDateTime) << 32) | Created.dwLowDateTime;
}

BOOL CALLBACK CollectCloudMusicWindowPids(HWND Window, LPARAM Context) {
  wchar_t ClassName[64]{};
  if (!GetClassNameW(Window, ClassName, int(std::size(ClassName))) ||
      (_wcsicmp(ClassName, kMainWindowClass) != 0 &&
       _wcsicmp(ClassName, kLyricsWindowClass) != 0)) {
    return TRUE;
  }
  DWORD ProcessId = 0;
  GetWindowThreadProcessId(Window, &ProcessId);
  auto &Pids = *reinterpret_cast<std::vector<DWORD> *>(Context);
  if (ProcessId && std::find(Pids.begin(), Pids.end(), ProcessId) == Pids.end()) {
    Pids.push_back(ProcessId);
  }
  return TRUE;
}

} // namespace

class CloudMusicMemoryReader::Impl {
public:
  explicit Impl(CloudMusicMemoryReader &Owner) : Q(Owner) {
    ReadTimer.setTimerType(Qt::PreciseTimer);
    ProbeTimer.setTimerType(Qt::CoarseTimer);
    QObject::connect(&ReadTimer, &QTimer::timeout, &Q,
                     [this] { TickRead(); });
    QObject::connect(&ProbeTimer, &QTimer::timeout, &Q,
                     [this] { TickProbe(); });
  }

  ~Impl() { CloseTarget(); }

  void Start() {
    if (Running) return;
    Running = true;
    ProbeTimer.start(kProbeIntervalMs);
    TickProbe();
  }

  void Stop() {
    if (!Running && !Process) return;
    Running = false;
    ProbeTimer.stop();
    ReadTimer.stop();
    CloseTarget();
    PublishUnavailable(QStringLiteral("reader stopped"));
  }

private:
  void PublishUnavailable(const QString &Diagnostic) {
    PlaybackSnapshot Snapshot;
    Snapshot.State = PlaybackState::Unavailable;
    Snapshot.Diagnostic = Diagnostic;
    Snapshot.SourceVersion = SourceVersion;
    Snapshot.ProcessId = ProcessId;
    Snapshot.ProcessCreated = ProcessCreated;
    Snapshot.Generation = Generation;
    Snapshot.Sequence = ++Sequence;
    emit Q.SnapshotReady(Snapshot);
  }

  void PublishUnsupported(const QString &Diagnostic) {
    PlaybackSnapshot Snapshot;
    Snapshot.State = PlaybackState::Unsupported;
    Snapshot.Diagnostic = Diagnostic;
    Snapshot.SourceVersion = SourceVersion;
    Snapshot.ProcessId = ProcessId;
    Snapshot.ProcessCreated = ProcessCreated;
    Snapshot.Generation = Generation;
    Snapshot.Sequence = ++Sequence;
    emit Q.SnapshotReady(Snapshot);
  }

  void CloseTarget() {
    if (Process) CloseHandle(Process);
    Process = nullptr;
    ProcessId = 0;
    ProcessCreated = 0;
    Base = 0;
    PlayerSize = 0;
    PositionAddress = 0;
    RateAddress = 0;
    VtableAddress = 0;
    CachedObjectAddress = 0;
    CachedTrackId.clear();
    LastSample.reset();
    FailedReadQpc = 0;
    Clock.Reset();
    CurrentState = PlaybackState::Unavailable;
    ProfileValid = false;
  }

  bool ProcessIdentityMatches() const {
    return Process && GetProcessId(Process) == ProcessId &&
        LiveProcessCreationTime(Process) == ProcessCreated;
  }

  bool PlayerModuleMatches() const {
    const auto GetInformation = K32ModuleInformation();
    if (!Process || !GetInformation || !Base || !PlayerSize) return false;
    MODULEINFO Information{};
    if (!GetInformation(
            Process, reinterpret_cast<HMODULE>(uintptr_t(Base)),
            &Information, DWORD(sizeof(Information)))) {
      return false;
    }
    return quint64(uintptr_t(Information.lpBaseOfDll)) == Base &&
        Information.SizeOfImage == PlayerSize;
  }

  bool TargetIdentityMatches() const {
    return ProfileValid && ProcessIdentityMatches() &&
        PlayerModuleMatches();
  }

  bool TrySelectMainProcess(DWORD CandidateId, QString &Diagnostic) {
    const auto Close = [](void *Handle) { CloseHandle(Handle); };
    std::unique_ptr<void, decltype(Close)> Candidate(
        OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
                    FALSE, CandidateId),
        Close);
    if (!Candidate) {
      if (GetLastError() == ERROR_ACCESS_DENIED)
        Diagnostic = QStringLiteral("cloudmusic process access denied");
      return false;
    }
    const auto Created = LiveProcessCreationTime(Candidate.get());
    if (!Created || GetProcessId(Candidate.get()) != CandidateId) return false;

    std::array<wchar_t, 32768> Path;
    DWORD PathLength = DWORD(Path.size());
    if (!QueryFullProcessImageNameW(Candidate.get(), 0, Path.data(),
                                    &PathLength)) {
      Diagnostic = QStringLiteral("cloudmusic executable path query failed");
      return false;
    }
    const wchar_t *Separator = std::wcsrchr(Path.data(), L'\\');
    if (_wcsicmp(Separator ? Separator + 1 : Path.data(), kExecutable) != 0)
      return false;

    const QString CommandLine = QueryCommandLine(Candidate.get());
    if (CommandLine.isEmpty()) {
      Diagnostic = QStringLiteral("cloudmusic process command line unavailable");
      return false;
    }
    if (CommandLine.contains(QStringLiteral("--type="), Qt::CaseInsensitive))
      return false;

    Process = Candidate.release();
    ProcessId = CandidateId;
    ProcessCreated = *Created;
    return true;
  }

  bool FindMainProcess(QString &Diagnostic) {
    const HANDLE Snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    bool ProcessListAvailable = false;
    if (Snapshot != INVALID_HANDLE_VALUE) {
      PROCESSENTRY32W Entry{};
      Entry.dwSize = sizeof(Entry);
      bool Found = false;
      if (Process32FirstW(Snapshot, &Entry)) {
        ProcessListAvailable = true;
        do {
          if (_wcsicmp(Entry.szExeFile, kExecutable) != 0 ||
              !TrySelectMainProcess(Entry.th32ProcessID, Diagnostic)) {
            continue;
          }
          Found = true;
          break;
        } while (Process32NextW(Snapshot, &Entry));
      }
      CloseHandle(Snapshot);
      if (Found) return true;
    }

    // A process snapshot may omit the player. Use its windows as ZZKEEP0002880000ZZ hints,
    // including hidden windows when the client is playing from the tray.
    std::vector<DWORD> WindowPids;
    const bool WindowListAvailable = EnumWindows(
        CollectCloudMusicWindowPids, reinterpret_cast<LPARAM>(&WindowPids));
    for (const DWORD CandidateId : WindowPids) {
      if (TrySelectMainProcess(CandidateId, Diagnostic)) return true;
    }

    if (Diagnostic.isEmpty()) {
      Diagnostic = ProcessListAvailable || WindowListAvailable
          ? QStringLiteral("cloudmusic main process not found")
          : QStringLiteral("cloudmusic process discovery failed");
    }
    return false;
  }

  std::optional<ModuleImage> GetModule(const wchar_t *Name) const {
    HANDLE Snapshot = CreateToolhelp32Snapshot(
        TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, ProcessId);
    if (Snapshot == INVALID_HANDLE_VALUE) return std::nullopt;
    MODULEENTRY32W Entry{};
    Entry.dwSize = sizeof(Entry);
    std::optional<ModuleImage> Result;
    if (Module32FirstW(Snapshot, &Entry)) {
      do {
        if (_wcsicmp(Entry.szModule, Name) == 0) {
          Result = ModuleImage{
              quint64(uintptr_t(Entry.modBaseAddr)), Entry.modBaseSize,
              QString::fromWCharArray(Entry.szExePath)};
          break;
        }
      } while (Module32NextW(Snapshot, &Entry));
    }
    CloseHandle(Snapshot);
    return Result;
  }

  bool ValidateTarget() {
    ValidationDiagnostic.clear();
    const auto Main = GetModule(kMainModule);
    const auto Player = GetModule(kPlayerModule);
    const auto Cef = GetModule(kCefModule);
    if (!Main) {
      ValidationDiagnostic =
          QStringLiteral("cloudmusic.exe module enumeration failed");
      return false;
    }
    if (!Player) {
      ValidationDiagnostic =
          QStringLiteral("cloudmusic.dll module enumeration failed");
      return false;
    }
    if (!Cef) {
      ValidationDiagnostic =
          QStringLiteral("libcef.dll module enumeration failed");
      return false;
    }
    if (!ProcessIdentityMatches()) {
      ValidationDiagnostic =
          QStringLiteral("process FILETIME changed or process handle expired");
      return false;
    }

    const QString MainHash = Sha256File(Main->Path);
    const QString PlayerHash = Sha256File(Player->Path);
    const QString CefHash = Sha256File(Cef->Path);
    SourceVersion =
        QStringLiteral("netease-%1/%2")
            .arg(QString::fromLatin1(kClientVersion))
            .arg(PlayerHash.left(12));

    ProfileValid = MainHash == QString::fromLatin1(kMainHash) &&
        PlayerHash == QString::fromLatin1(kPlayerHash) &&
        CefHash == QString::fromLatin1(kCefHash);
    if (!ProfileValid) {
      ValidationDiagnostic = QStringLiteral(
          "module SHA-256 does not match the profiled CloudMusic build");
      return false;
    }

    Base = Player->Base;
    PlayerSize = Player->Size;
    const auto Vtable = Player->Rva(kAudioPlayerVtableRva);
    const auto Position = Player->Rva(kPositionRva);
    const auto Rate = Player->Rva(kRateRva);
    PlaybackInfoHandler = Player->Rva(kPlaybackInfoHandlerRva);
    PlayedTimeHandler = Player->Rva(kPlayedTimeHandlerRva);
    PlayProgressHandler = Player->Rva(kPlayProgressHandlerRva);
    SeekHandler = Player->Rva(kSeekHandlerRva);
    PlayStateHandler = Player->Rva(kPlayStateHandlerRva);
    if (!Vtable || !Position || !Rate || !PlaybackInfoHandler ||
        !PlayedTimeHandler || !PlayProgressHandler) {
      ProfileValid = false;
      ValidationDiagnostic =
          QStringLiteral("profiled RVA lies outside cloudmusic.dll");
      return false;
    }
    VtableAddress = *Vtable;
    PositionAddress = *Position;
    RateAddress = *Rate;
    if (!TargetIdentityMatches()) {
      ValidationDiagnostic =
          QStringLiteral("module base/size changed during profile validation");
      return false;
    }
    return true;
  }

  std::optional<PlayerObject> ValidatePlayerObject(quint64 Address) const {
    std::array<BYTE, kObjectHeaderSize> Header{};
    if (!ReadBytes(Process, Address, Header.data(), Header.size())) {
      return std::nullopt;
    }
    quint64 Vtable = 0;
    quint64 PlayIdPointer = 0;
    quint64 PlayIdLength = 0;
    quint64 PlayIdCapacity = 0;
    std::memcpy(&Vtable, Header.data(), sizeof(Vtable));
    std::memcpy(&PlayIdPointer, Header.data() + 0xa0, sizeof(PlayIdPointer));
    std::memcpy(&PlayIdLength, Header.data() + 0xb0, sizeof(PlayIdLength));
    std::memcpy(&PlayIdCapacity, Header.data() + 0xb8,
                sizeof(PlayIdCapacity));
    static constexpr char PlayerName[] = "audioplayer";
    if (Vtable != VtableAddress ||
        std::memcmp(Header.data() + 8, PlayerName, sizeof(PlayerName)) != 0 ||
        !PlayIdPointer || PlayIdLength == 0 ||
        PlayIdLength > kMaximumPlayIdBytes ||
        PlayIdCapacity < PlayIdLength ||
        PlayIdCapacity > 64 * 1024) {
      return std::nullopt;
    }

    QByteArray Bytes(int(PlayIdLength), Qt::Uninitialized);
    if (!ReadBytes(Process, PlayIdPointer, Bytes.data(),
                   SIZE_T(Bytes.size())) ||
        Bytes.contains('\0')) {
      return std::nullopt;
    }
    const QString PlayId = QString::fromLatin1(Bytes);
    const auto TrackId = ExtractTrackId(PlayId);
    if (!TrackId) return std::nullopt;
    return PlayerObject{Address, Vtable, PlayIdPointer, PlayIdLength,
                        PlayIdCapacity, PlayId, *TrackId};
  }

  std::optional<PlayerObject> FindPlayerObject() const {
    SYSTEM_INFO System{};
    GetSystemInfo(&System);
    quint64 Address =
        quint64(uintptr_t(System.lpMinimumApplicationAddress));
    const quint64 Maximum =
        quint64(uintptr_t(System.lpMaximumApplicationAddress));
    quint64 TotalRead = 0;
    MEMORY_BASIC_INFORMATION Region{};
    std::vector<BYTE> Buffer(kObjectScanChunk);

    while (Address < Maximum && TotalRead < kMaximumScanBytes) {
      if (!VirtualQueryEx(Process,
                          reinterpret_cast<const void *>(uintptr_t(Address)),
                          &Region, sizeof(Region))) {
        const quint64 Advance =
            quint64(std::max<DWORD>(System.dwPageSize, 0x1000));
        if (Address > Maximum - Advance) break;
        Address += Advance;
        continue;
      }
      const quint64 RegionBase = quint64(uintptr_t(Region.BaseAddress));
      const quint64 RegionSize = quint64(Region.RegionSize);
      const quint64 RegionEnd =
          RegionSize > Maximum - RegionBase ? Maximum : RegionBase + RegionSize;
      const quint64 Advance = RegionEnd > Address ? RegionEnd - Address
                                                  : quint64(System.dwPageSize);

      if (Region.State == MEM_COMMIT && Region.Type == MEM_PRIVATE &&
          !(Region.Protect & PAGE_GUARD) &&
          IsReadableProtection(Region.Protect)) {
        for (quint64 Offset = 0;
             Offset < RegionSize && TotalRead < kMaximumScanBytes;) {
          const SIZE_T Bytes = SIZE_T(std::min<quint64>(
              kObjectScanChunk, RegionSize - Offset));
          if (ReadBytes(Process, RegionBase + Offset, Buffer.data(), Bytes)) {
            TotalRead += Bytes;
            for (SIZE_T Index = 0; Index + sizeof(quint64) <= Bytes;
                 ++Index) {
              const quint64 Candidate = RegionBase + Offset + Index;
              if (Candidate % sizeof(quint64) != 0) continue;
              quint64 Value = 0;
              std::memcpy(&Value, Buffer.data() + Index, sizeof(Value));
              if (Value != VtableAddress) continue;
              if (const auto Object = ValidatePlayerObject(Candidate)) {
                return Object;
              }
            }
          }
          if (Bytes >= RegionSize - Offset) break;
          if (Bytes <= sizeof(quint64) - 1) break;
          Offset += quint64(Bytes - (sizeof(quint64) - 1));
        }
      }
      if (Advance == 0) break;
      Address += Advance;
    }
    return std::nullopt;
  }

  std::optional<RawSample> ReadAtomicPass(quint64 ObjectAddress) const {
    if (!TargetIdentityMatches()) return std::nullopt;

    const auto Before = ValidatePlayerObject(ObjectAddress);
    if (!Before) return std::nullopt;

    const qint64 BeforeQpc = PerformanceCounter();
    std::array<BYTE, sizeof(double) * 2> Clock{};
    if (!ReadBytes(Process, PositionAddress, Clock.data(), Clock.size())) {
      return std::nullopt;
    }
    const qint64 AfterQpc = PerformanceCounter();

    double Position = 0.0;
    double Rate = 0.0;
    std::memcpy(&Position, Clock.data(), sizeof(Position));
    std::memcpy(&Rate, Clock.data() + sizeof(double), sizeof(Rate));
    if (!std::isfinite(Position) || !std::isfinite(Rate) ||
        Position < -0.1 || Position > kMaximumPositionSeconds ||
        Rate < 0.0 || Rate > 8.0 || BeforeQpc <= 0 || AfterQpc < BeforeQpc) {
      return std::nullopt;
    }

    const auto After = ValidatePlayerObject(ObjectAddress);
    if (!After || !SameObjectIdentity(*Before, *After) ||
        !TargetIdentityMatches()) {
      return std::nullopt;
    }
    return RawSample{*After, Position, Rate, AfterQpc};
  }

  std::optional<RawSample> ReadConsistentSample(
      quint64 ObjectAddress) const {
    std::array<RawSample, 3> Samples{};
    for (RawSample &Sample : Samples) {
      const auto Candidate = ReadAtomicPass(ObjectAddress);
      if (!Candidate) return std::nullopt;
      Sample = *Candidate;
    }

    const PlayerObject &Identity = Samples.front().Object;
    const qint64 Frequency = PerformanceFrequency();
    if (Frequency <= 0) return std::nullopt;
    for (const RawSample &Sample : Samples) {
      if (!SameObjectIdentity(Identity, Sample.Object) ||
          std::abs(Sample.Rate - Samples.front().Rate) > 1e-6) {
        return std::nullopt;
      }
    }
    for (size_t Index = 1; Index < Samples.size(); ++Index) {
      const RawSample &Previous = Samples[Index - 1];
      const RawSample &Current = Samples[Index];
      const double ElapsedSeconds =
          double(Current.SampleQpc - Previous.SampleQpc) / double(Frequency);
      const double Delta =
          Current.PositionSeconds - Previous.PositionSeconds;
      const double AllowedAdvance =
          std::max(0.0, ElapsedSeconds) * Samples.front().Rate +
          kIntraTransactionSlackSeconds;
      if (ElapsedSeconds < 0.0 || Delta < -kSeekBackwardSeconds ||
          Delta > AllowedAdvance) {
        return std::nullopt;
      }
    }
    return Samples.back();
  }

  void SetReadInterval(int IntervalMs) {
    if (!Running) return;
    if (ProbeTimer.isActive()) ProbeTimer.stop();
    if (!ReadTimer.isActive() || ReadTimer.interval() != IntervalMs) {
      ReadTimer.start(IntervalMs);
    }
  }

  void EnterProbe(const QString &Diagnostic) {
    ReadTimer.stop();
    LastSample.reset();
    Clock.Reset();
    CurrentState = PlaybackState::Unsupported;
    CachedObjectAddress = 0;
    if (Running && !ProbeTimer.isActive()) {
      ProbeTimer.start(kProbeIntervalMs);
    }
    PublishUnsupported(Diagnostic);
  }

  void EnterUnavailable(const QString &Diagnostic) {
    ReadTimer.stop();
    CloseTarget();
    if (Running && !ProbeTimer.isActive()) {
      ProbeTimer.start(kProbeIntervalMs);
    }
    PublishUnavailable(Diagnostic);
  }

  void TickProbe() {
    if (!Running) return;
    if (!ProcessIdentityMatches()) {
      CloseTarget();
      QString DiscoveryDiagnostic;
      if (!FindMainProcess(DiscoveryDiagnostic)) {
        ReadTimer.stop();
        PublishUnavailable(DiscoveryDiagnostic);
        return;
      }
    }

    if (!ProfileValid) {
      if (!ValidateTarget()) {
        ReadTimer.stop();
        PublishUnsupported(ValidationDiagnostic.isEmpty()
                               ? QStringLiteral("target validation failed")
                               : ValidationDiagnostic);
        return;
      }
      ++Generation;
      LastSample.reset();
    }

    // Closing the ZZKEEP0002900000ZZ can leave the native player running in the tray.
    // Playback availability depends on process identity and validated data.
    const auto Object = FindPlayerObject();
    if (!Object) {
      ReadTimer.stop();
      PublishUnsupported(
          QStringLiteral("audioplayer object was not found in private memory"));
      return;
    }
    CachedObjectAddress = Object->Address;
    ProbeTimer.stop();
    CurrentState = PlaybackState::Buffering;
    LastSample.reset();
    SetReadInterval(kPlayingIntervalMs);
  }

  void TickRead() {
    if (!Running) return;
    if (!TargetIdentityMatches()) {
      EnterUnavailable(QStringLiteral("target process identity changed"));
      return;
    }
    if (!CachedObjectAddress) {
      EnterProbe(
          QStringLiteral("audioplayer object cache was invalidated"));
      return;
    }

    const auto CurrentObject = ValidatePlayerObject(CachedObjectAddress);
    if (!CurrentObject) {
      EnterProbe(
          QStringLiteral("audioplayer vtable or SongId is no longer valid"));
      return;
    }

    if (!LastSample || LastSample->ObjectAddress != CurrentObject->Address ||
        LastSample->TrackId != CurrentObject->TrackId ||
        LastSample->PlayId != CurrentObject->PlayId) {
      CachedTrackId = CurrentObject->TrackId;
      Clock.Reset();
      ++Generation;
    }

    const auto Sample = ReadConsistentSample(CachedObjectAddress);
    if (!Sample) {
      const qint64 Now = PerformanceCounter();
      if (FailedReadQpc <= 0)
        FailedReadQpc = Now;
      if (double(Now - FailedReadQpc) * 1000.0 /
              double(PerformanceFrequency()) < kTransientReadGraceMs) {
        // The client can mutate its player between the three read passes.
        // Retain the last bounded frame while retrying at the playing cadence.
        SetReadInterval(kPlayingIntervalMs);
        return;
      }
      FailedReadQpc = 0;
      EnterProbe(QStringLiteral(
          "native object/clock failed consistency validation for 100 ms"));
      return;
    }
    FailedReadQpc = 0;

    PlaybackSnapshot Snapshot;
    Snapshot.State = PlaybackState::Buffering;
    Snapshot.PositionValid = true;
    Snapshot.TrackId = Sample->Object.TrackId;
    Snapshot.PlayId = Sample->Object.PlayId;
    Snapshot.SourceVersion = SourceVersion;
    Snapshot.PositionMs =
        qRound64(std::max(0.0, Sample->PositionSeconds) * 1000.0);
    Snapshot.Rate = Sample->Rate;
    Snapshot.AnchorQpc = Sample->SampleQpc;
    Snapshot.SampleQpc = Sample->SampleQpc;
    Snapshot.Frequency = PerformanceFrequency();
    Snapshot.ProcessId = ProcessId;
    Snapshot.ProcessCreated = ProcessCreated;
    Snapshot.Generation = Generation;
    Snapshot.Sequence = ++Sequence;
    Snapshot = Clock.Observe(Snapshot);
    CurrentState = Snapshot.State;
    Generation = Snapshot.Generation;
    LastSample = PreviousSample{Sample->Object.Address, Sample->Object.TrackId,
                                Sample->Object.PlayId, Sample->PositionSeconds,
                                Sample->Rate, Sample->SampleQpc};
    switch (CurrentState) {
    case PlaybackState::Playing:
      Snapshot.Diagnostic =
          QStringLiteral("native CloudMusic playback clock");
      break;
    case PlaybackState::Paused:
      Snapshot.Diagnostic =
          QStringLiteral("native CloudMusic position is stationary");
      break;
    case PlaybackState::Seeking:
      Snapshot.Diagnostic = QStringLiteral(
          "native position discontinuity; rebuilding clock generation");
      break;
    default:
      Snapshot.Diagnostic =
          QStringLiteral("collecting a second native position sample");
      break;
    }
    emit Q.SnapshotReady(Snapshot);

    switch (CurrentState) {
    case PlaybackState::Paused:
      SetReadInterval(kPausedIntervalMs);
      break;
    case PlaybackState::Playing:
    case PlaybackState::Buffering:
    case PlaybackState::Seeking:
      SetReadInterval(kPlayingIntervalMs);
      break;
    default:
      SetReadInterval(kProbeIntervalMs);
      break;
    }
  }

  CloudMusicMemoryReader &Q;
  QTimer ReadTimer;
  QTimer ProbeTimer;
  HANDLE Process = nullptr;
  quint32 ProcessId = 0;
  quint64 ProcessCreated = 0;
  quint64 Base = 0;
  DWORD PlayerSize = 0;
  quint64 VtableAddress = 0;
  quint64 PositionAddress = 0;
  quint64 RateAddress = 0;
  quint64 CachedObjectAddress = 0;
  QString CachedTrackId;
  QString SourceVersion;
  QString ValidationDiagnostic;
  std::optional<PreviousSample> LastSample;
  qint64 FailedReadQpc = 0;
  PlaybackClock Clock;
  PlaybackState CurrentState = PlaybackState::Unavailable;
  quint64 Generation = 0;
  quint64 Sequence = 0;
  bool Running = false;
  bool ProfileValid = false;
  std::optional<quint64> PlaybackInfoHandler;
  std::optional<quint64> PlayedTimeHandler;
  std::optional<quint64> PlayProgressHandler;
  std::optional<quint64> SeekHandler;
  std::optional<quint64> PlayStateHandler;
};

CloudMusicMemoryReader::CloudMusicMemoryReader(QObject *Parent)
    : QObject(Parent), D(std::make_unique<Impl>(*this)) {}

CloudMusicMemoryReader::~CloudMusicMemoryReader() = default;

void CloudMusicMemoryReader::Start() { D->Start(); }

void CloudMusicMemoryReader::Stop() { D->Stop(); }

} // namespace ZZKEEP0002860000ZZ::Music
