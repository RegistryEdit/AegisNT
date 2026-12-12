#pragma once

// VMX-根独立机制。该平台适配器拥有CPU条目，完整
// 状态捕获、VMCS 操作和硬件。该核心从未调用 Windows。
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace AegisNT::Monitor {

constexpr unsigned MaxCpus = 64;
constexpr std::uint64_t PauseLeaseUs = 300'000'000;
constexpr std::uint64_t DefaultStopBudgetUs = 1'000'000;

enum class State : std::uint32_t {
    Unprepared, Running, PublishingStop, StopRequested, Stopped,
    Stepping, StoppingStep, CapturingStep, PreparingResume, Released, IntegrityFailure
};
enum class Result : std::uint32_t {
    Ok, InvalidState, InvalidCpu, StaleEpoch, IncompleteCapture,
    WaitingForCpus, IntegrityFailure, StopTimeout, StepTimeout, ConsoleLost
};
enum class StopReason : std::uint32_t {
    Requested, Breakpoint, Exception, Step, StopTimeout, LeaseExpired, ConsoleLost
};
enum class StepOutcome : std::uint32_t {
    None, InstructionCompleted, EmulatedInstructionCompleted,
    ExceptionBeforeCompletion, Timeout, Cancelled
};
enum class StepOwner : std::uint32_t { None, Debugger, EptRestore };

// 布局与 Windows x64 展开寄存器编号一致，而不是 PUSH 顺序。
struct IntegerContext {
    std::uint64_t gpr[16]{}; // ZZKEEP0007770000ZZ ZZKEEP0007770001ZZ ZZKEEP0007770002ZZ ZZKEEP0007770003ZZ ZZKEEP0007770004ZZ RBP RSI RDI ZZKEEP0007770005ZZ..ZZKEEP0007770006ZZ
    std::uint64_t rip = 0, rflags = 0;
};
struct CpuContext {
    IntegerContext integer{};
    std::uint64_t cr0 = 0, cr2 = 0, cr3 = 0, cr4 = 0, cr8 = 0;
    std::uint64_t dr[8]{};
    std::uint64_t captureTimeUs = 0;
    // Complete 表示适配器还保存了所有启用的 XSTATE、描述符、
    // VMCS CPU 专用存储中的可中断性和挂起/引导事件。
    bool complete = false;
};
struct StopSnapshot {
    State state = State::Unprepared;
    StopReason reason = StopReason::Requested;
    StepOutcome stepOutcome = StepOutcome::None;
    std::uint64_t epoch = 0, expectedMask = 0, stoppedMask = 0;
    std::uint64_t preparedMask = 0, resumedMask = 0, resumeBarrierMask = 0;
    std::uint64_t firstCaptureUs = 0, lastCaptureUs = 0;
    std::uint64_t leaseDeadlineUs = 0;
    std::uint64_t contextRevision = 0, stepTicket = 0;
    unsigned stepCpu = MaxCpus;
    bool coherent = false;
};

struct Requirements {
    bool intelX64 = false;
    unsigned logicalCpus = 0, processorGroups = 0;
    bool fixedTopology = false;
    bool vmx = false, ept = false, preemptionTimer = false;
    bool externalHypervisor = false, nestedValidated = false;
    bool independentCr3 = false, independentIdtTssIst = false;
    bool completeXstate = false, eventStatePreserved = false;
    bool rootDependencyAudit = false;
    bool eptHookActive = false;
    bool framebufferOwnership = false, framebufferRestoreValidated = false;
    bool sharedXhciOwnership = false, sharedXhciRestoreValidated = false;
    bool keyboardPollingValidated = false, monotonicClockValidated = false;
};
enum ReadinessFailure : std::uint64_t {
    WrongArchitecture = 1ull << 0, InvalidTopology = 1ull << 1,
    MissingVmxEptTimer = 1ull << 2, OuterHypervisor = 1ull << 3,
    MissingIndependentHostState = 1ull << 4, IncompleteCpuState = 1ull << 5,
    RootDependenciesUnaudited = 1ull << 6, ExistingEptHooks = 1ull << 7,
    DisplayNotValidated = 1ull << 8, SharedUsbNotValidated = 1ull << 9,
    ClockNotValidated = 1ull << 10
};
std::uint64_t ReadinessFailures(const Requirements&) noexcept;
const char* ReadinessFailureText(ReadinessFailure) noexcept;

// 协调器命令（Begin*/Poll/Activity）由一个 VMX-root 序列化
// 所有者。 CPU 确认函数可以在不同的 CPU 上同时运行。
// 必须在将对象发布到其他 CPU 之前完成准备。背景
// 查询可以脱离所有者运行：原子复制的槽和修订拒绝
// 快照不一致。完成捕获/恢复工作后确认。
class Coordinator final {
public:
    bool Prepare(const Requirements&, std::uint64_t nowUs) noexcept;
    Result BeginStop(StopReason, std::uint64_t nowUs,
                     std::uint64_t budgetUs = DefaultStopBudgetUs) noexcept;
    Result CpuStopped(unsigned cpu, std::uint64_t epoch,
                      const CpuContext&) noexcept;
    Result Poll(std::uint64_t nowUs, bool consoleAlive = true) noexcept;
    Result BeginResume() noexcept;
    Result CpuPrepared(unsigned cpu, std::uint64_t epoch,
                       bool originalContextIntact) noexcept;
    Result CommitResume() noexcept;
    Result CpuResumed(unsigned cpu, std::uint64_t epoch) noexcept;
    Result BeginStep(unsigned cpu, std::uint64_t nowUs,
                     std::uint64_t budgetUs) noexcept;
    Result FinishStep(unsigned cpu, std::uint64_t epoch, std::uint64_t stepTicket,
                      const CpuContext&, StepOutcome) noexcept;
    void KeyboardActivity(std::uint64_t nowUs) noexcept;
    void MarkContextCorrupt(unsigned cpu) noexcept;
    StopSnapshot Snapshot() const noexcept;
    bool CopyStoppedContext(unsigned cpu, CpuContext&) const noexcept;
    State CurrentState() const noexcept { return current.load(std::memory_order_acquire); }
    std::uint64_t Epoch() const noexcept { return epoch.load(std::memory_order_acquire); }
    std::uint64_t StepTicket() const noexcept { return stepTicket.load(std::memory_order_acquire); }
    // 这些掩码/命令告诉适配器哪些 CPU 必须会合。他们
    // 从不代表适配器执行交叉 CPU VMREAD/VMWRITE。
    bool CpuMustStop(unsigned cpu) const noexcept;
    bool CpuMayStep(unsigned cpu) const noexcept;
private:
    bool ValidCpu(unsigned cpu) const noexcept;
    bool LockCapture(unsigned cpu) noexcept;
    void UnlockCapture(unsigned cpu) noexcept;
    void StoreContext(unsigned cpu, const CpuContext&) noexcept;
    bool LoadContext(unsigned cpu, CpuContext&) const noexcept;
    static std::uint64_t Deadline(std::uint64_t nowUs, std::uint64_t budget) noexcept;
    struct ContextSlot {
        std::atomic<std::uint64_t> sequence{0};
        std::atomic<std::uint64_t> words[33]{};
    };
    std::atomic<State> current{State::Unprepared};
    std::atomic<std::uint64_t> epoch{0}, stopped{0}, prepared{0}, resumed{0}, corrupt{0};
    std::atomic<std::uint64_t> leaseDeadline{0};
    std::atomic<std::uint64_t> captureInFlight{0}, contextRevision{0}, stepTicket{0};
    std::atomic<std::uint64_t> resumeBarrier{0};
    std::atomic<bool> resumeAfterStep{false};
    std::uint64_t expected = 0, stopDeadline = 0, stepDeadline = 0;
    unsigned cpuCount = 0;
    std::atomic<unsigned> stepCpu{MaxCpus};
    std::atomic<StopReason> reason{StopReason::Requested};
    std::atomic<StepOutcome> outcome{StepOutcome::None};
    ContextSlot contexts[MaxCpus]{};
};

// VMCS MTF 钻头的一位所有者。 EPT 恢复和调试器单步必须
// 在此进行仲裁，而不是单独清除同一控制位。
class StepArbiter final {
public:
    bool Acquire(StepOwner owner) noexcept;
    bool Release(StepOwner owner) noexcept;
    StepOwner Owner() const noexcept { return owner.load(std::memory_order_acquire); }
private:
    std::atomic<StepOwner> owner{StepOwner::None};
};

static_assert(std::atomic<std::uint64_t>::is_always_lock_free);
static_assert(std::atomic<State>::is_always_lock_free);
static_assert(std::atomic<StepOwner>::is_always_lock_free);
static_assert(std::atomic<bool>::is_always_lock_free);
} // 命名空间 AegisNT::Monitor
