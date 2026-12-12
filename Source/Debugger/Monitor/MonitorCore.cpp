#include "MonitorCore.h"
#include <limits>

namespace AegisNT::Monitor {
std::uint64_t ReadinessFailures(const Requirements& r) noexcept {
    std::uint64_t flags = 0;
    if (!r.intelX64) flags |= WrongArchitecture;
    if (!r.logicalCpus || r.logicalCpus > MaxCpus || r.processorGroups != 1 || !r.fixedTopology)
        flags |= InvalidTopology;
    if (!r.vmx || !r.ept || !r.preemptionTimer) flags |= MissingVmxEptTimer;
    if (r.externalHypervisor && !r.nestedValidated) flags |= OuterHypervisor;
    if (!r.independentCr3 || !r.independentIdtTssIst) flags |= MissingIndependentHostState;
    if (!r.completeXstate || !r.eventStatePreserved) flags |= IncompleteCpuState;
    if (!r.rootDependencyAudit) flags |= RootDependenciesUnaudited;
    if (r.eptHookActive) flags |= ExistingEptHooks;
    if (!r.framebufferOwnership || !r.framebufferRestoreValidated) flags |= DisplayNotValidated;
    if (!r.sharedXhciOwnership || !r.sharedXhciRestoreValidated || !r.keyboardPollingValidated)
        flags |= SharedUsbNotValidated;
    if (!r.monotonicClockValidated) flags |= ClockNotValidated;
    return flags;
}
const char* ReadinessFailureText(ReadinessFailure flag) noexcept {
    switch (flag) {
    case WrongArchitecture: return "Intel x64 monitor target required";
    case InvalidTopology: return "One fixed processor group with 1-64 logical CPUs required";
    case MissingVmxEptTimer: return "VMX, EPT and VMX preemption timer not validated";
    case OuterHypervisor: return "An outer hypervisor is active; nested monitor not validated";
    case MissingIndependentHostState: return "Independent root CR3 / IDT / TSS / IST not installed";
    case IncompleteCpuState: return "Complete XSTATE and pending-event preservation not validated";
    case RootDependenciesUnaudited: return "VMX-root dependency closure not audited";
    case ExistingEptHooks: return "Existing EPT hooks conflict with debugger MTF ownership";
    case DisplayNotValidated: return "Linear scanout ownership and restoration not validated";
    case SharedUsbNotValidated: return "Shared xHCI keyboard handoff and restoration not validated";
    case ClockNotValidated: return "Independent monotonic root clock not validated";
    default: return "Unknown monitor preparation failure";
    }
}
std::uint64_t Coordinator::Deadline(std::uint64_t now, std::uint64_t budget) noexcept {
    return budget > UINT64_MAX - now ? UINT64_MAX : now + budget;
}
bool Coordinator::ValidCpu(unsigned cpu) const noexcept { return cpu < cpuCount; }
bool Coordinator::LockCapture(unsigned cpu) noexcept {
    const auto bit = std::uint64_t{1} << cpu;
    return !(captureInFlight.fetch_or(bit, std::memory_order_acq_rel) & bit);
}
void Coordinator::UnlockCapture(unsigned cpu) noexcept {
    captureInFlight.fetch_and(~(std::uint64_t{1} << cpu), std::memory_order_release);
}
void Coordinator::StoreContext(unsigned cpu, const CpuContext& context) noexcept {
    auto& slot = contexts[cpu];
    slot.sequence.fetch_add(1, std::memory_order_acq_rel);
    // 每个单词都是原子的：与新步骤竞争的脱离所有者快照不能
    // 导致 C++ 数据争用。序列检查仍然拒绝不一致的副本。
    for (unsigned i = 0; i < 16; ++i) slot.words[i].store(context.integer.gpr[i], std::memory_order_relaxed);
    slot.words[16].store(context.integer.rip, std::memory_order_relaxed);
    slot.words[17].store(context.integer.rflags, std::memory_order_relaxed);
    slot.words[18].store(context.cr0, std::memory_order_relaxed);
    slot.words[19].store(context.cr2, std::memory_order_relaxed);
    slot.words[20].store(context.cr3, std::memory_order_relaxed);
    slot.words[21].store(context.cr4, std::memory_order_relaxed);
    slot.words[22].store(context.cr8, std::memory_order_relaxed);
    for (unsigned i = 0; i < 8; ++i) slot.words[23 + i].store(context.dr[i], std::memory_order_relaxed);
    slot.words[31].store(context.captureTimeUs, std::memory_order_relaxed);
    slot.words[32].store(context.complete ? 1 : 0, std::memory_order_relaxed);
    slot.sequence.fetch_add(1, std::memory_order_release);
}
bool Coordinator::LoadContext(unsigned cpu, CpuContext& context) const noexcept {
    const auto& slot = contexts[cpu];
    const auto sequence = slot.sequence.load(std::memory_order_acquire);
    if (sequence & 1) return false;
    for (unsigned i = 0; i < 16; ++i) context.integer.gpr[i] = slot.words[i].load(std::memory_order_relaxed);
    context.integer.rip = slot.words[16].load(std::memory_order_relaxed);
    context.integer.rflags = slot.words[17].load(std::memory_order_relaxed);
    context.cr0 = slot.words[18].load(std::memory_order_relaxed);
    context.cr2 = slot.words[19].load(std::memory_order_relaxed);
    context.cr3 = slot.words[20].load(std::memory_order_relaxed);
    context.cr4 = slot.words[21].load(std::memory_order_relaxed);
    context.cr8 = slot.words[22].load(std::memory_order_relaxed);
    for (unsigned i = 0; i < 8; ++i) context.dr[i] = slot.words[23 + i].load(std::memory_order_relaxed);
    context.captureTimeUs = slot.words[31].load(std::memory_order_relaxed);
    context.complete = slot.words[32].load(std::memory_order_relaxed) != 0;
    std::atomic_thread_fence(std::memory_order_acquire);
    return sequence == slot.sequence.load(std::memory_order_acquire);
}
bool Coordinator::Prepare(const Requirements& r, std::uint64_t now) noexcept {
    if (CurrentState() != State::Unprepared || ReadinessFailures(r)) return false;
    cpuCount = r.logicalCpus;
    expected = cpuCount == 64 ? UINT64_MAX : (std::uint64_t{1} << cpuCount) - 1;
    leaseDeadline.store(Deadline(now, PauseLeaseUs), std::memory_order_relaxed);
    current.store(State::Running, std::memory_order_release);
    return true;
}
Result Coordinator::BeginStop(StopReason stopReason, std::uint64_t now, std::uint64_t budget) noexcept {
    State was = State::Running;
    if (!current.compare_exchange_strong(was, State::PublishingStop, std::memory_order_acq_rel))
        return Result::InvalidState;
    // 纪元零表示没有活动的交会点。永远不要允许划时代。
    if (Epoch() == UINT64_MAX) {
        current.store(State::IntegrityFailure, std::memory_order_release);
        return Result::IntegrityFailure;
    }
    if (captureInFlight.load(std::memory_order_acquire)) {
        auto publishing = State::PublishingStop;
        current.compare_exchange_strong(publishing, State::Running, std::memory_order_acq_rel);
        return Result::WaitingForCpus;
    }
    stopped.store(0, std::memory_order_relaxed);
    prepared.store(0, std::memory_order_relaxed);
    resumed.store(0, std::memory_order_relaxed);
    corrupt.store(0, std::memory_order_relaxed);
    resumeBarrier.store(0, std::memory_order_relaxed);
    reason = stopReason; outcome = StepOutcome::None; stepCpu = MaxCpus;
    resumeAfterStep.store(false, std::memory_order_relaxed);
    stopDeadline = Deadline(now, budget);
    leaseDeadline.store(Deadline(now, PauseLeaseUs), std::memory_order_relaxed);
    epoch.fetch_add(1, std::memory_order_release);
    was = State::PublishingStop;
    return current.compare_exchange_strong(was, State::StopRequested, std::memory_order_acq_rel) ?
        Result::Ok : Result::IntegrityFailure;
}
Result Coordinator::CpuStopped(unsigned cpu, std::uint64_t stopEpoch, const CpuContext& context) noexcept {
    if (!ValidCpu(cpu)) return Result::InvalidCpu;
    if (!context.complete) return Result::IncompleteCapture;
    if (!LockCapture(cpu)) return Result::InvalidState;
    if (stopEpoch != Epoch()) { UnlockCapture(cpu); return Result::StaleEpoch; }
    if (CurrentState() != State::StopRequested) { UnlockCapture(cpu); return Result::InvalidState; }
    const auto bit = std::uint64_t{1} << cpu;
    // 每个 CPU 都有一个根执行流，并发布一次自己的槽。
    if (stopped.load(std::memory_order_acquire) & bit) { UnlockCapture(cpu); return Result::InvalidState; }
    StoreContext(cpu, context);
    stopped.fetch_or(bit, std::memory_order_release);
    // 运行中捕获不包括恢复提交/重新启动，直到此发布
    // 完成。迟到的 ACK 永远无法恢复已取消的停止生成。
    const auto state = CurrentState();
    UnlockCapture(cpu);
    if (state == State::IntegrityFailure) return Result::IntegrityFailure;
    return state == State::StopRequested || state == State::Stopped || state == State::Stepping ||
           state == State::StoppingStep || state == State::CapturingStep ? Result::Ok : Result::InvalidState;
}
Result Coordinator::Poll(std::uint64_t now, bool consoleAlive) noexcept {
    auto state = CurrentState();
    if (state == State::StopRequested) {
        if (stopped.load(std::memory_order_acquire) == expected) {
            contextRevision.fetch_add(1, std::memory_order_release);
            auto expectedState = State::StopRequested;
            return current.compare_exchange_strong(expectedState, State::Stopped, std::memory_order_acq_rel) ?
                Result::Ok : Result::IntegrityFailure;
        }
        if (now >= stopDeadline || !consoleAlive) {
            reason = !consoleAlive ? StopReason::ConsoleLost : StopReason::StopTimeout;
            BeginResume();
            return !consoleAlive ? Result::ConsoleLost : Result::StopTimeout;
        }
        return Result::WaitingForCpus;
    }
    if (state == State::Stepping && (now >= stepDeadline || !consoleAlive ||
        now >= leaseDeadline.load(std::memory_order_acquire))) {
        const bool leaseExpired = now >= leaseDeadline.load(std::memory_order_acquire);
        auto stepping = State::Stepping;
        if (!current.compare_exchange_strong(stepping, State::StoppingStep, std::memory_order_acq_rel))
            return Result::WaitingForCpus;
        outcome = StepOutcome::Timeout;
        if (!consoleAlive || leaseExpired) {
            resumeAfterStep.store(true, std::memory_order_release);
            reason.store(consoleAlive ? StopReason::LeaseExpired : StopReason::ConsoleLost, std::memory_order_release);
        }
        // 选定的 CPU 在下一次根条目/捕获之前不会停止。
        return Result::StepTimeout;
    }
    if (state == State::Stopped && (resumeAfterStep.load(std::memory_order_acquire) ||
        !consoleAlive || now >= leaseDeadline.load(std::memory_order_acquire))) {
        if (!resumeAfterStep.exchange(false, std::memory_order_acq_rel))
            reason = consoleAlive ? StopReason::LeaseExpired : StopReason::ConsoleLost;
        return BeginResume();
    }
    if (state == State::PreparingResume) return CommitResume();
    if (state == State::Released) {
        if (resumed.load(std::memory_order_acquire) != expected) return Result::WaitingForCpus;
        auto released = State::Released;
        return current.compare_exchange_strong(released, State::Running, std::memory_order_acq_rel) ?
            Result::Ok : Result::IntegrityFailure;
    }
    return state == State::IntegrityFailure ? Result::IntegrityFailure : Result::Ok;
}
Result Coordinator::BeginResume() noexcept {
    auto state = CurrentState();
    if (state != State::Stopped && state != State::StopRequested) return Result::InvalidState;
    if (corrupt.load(std::memory_order_acquire)) {
        current.store(State::IntegrityFailure, std::memory_order_release);
        return Result::IntegrityFailure;
    }
    prepared.store(0, std::memory_order_relaxed);
    resumed.store(0, std::memory_order_relaxed);
    return current.compare_exchange_strong(state, State::PreparingResume, std::memory_order_acq_rel) ?
        Result::Ok : Result::IntegrityFailure;
}
Result Coordinator::CpuPrepared(unsigned cpu, std::uint64_t stopEpoch, bool intact) noexcept {
    if (!ValidCpu(cpu)) return Result::InvalidCpu;
    if (stopEpoch != Epoch()) return Result::StaleEpoch;
    if (CurrentState() != State::PreparingResume) return Result::InvalidState;
    if (captureInFlight.load(std::memory_order_acquire) & (std::uint64_t{1} << cpu))
        return Result::WaitingForCpus;
    if (!intact) {
        MarkContextCorrupt(cpu);
        return Result::IntegrityFailure;
    }
    // 仅在此 CPU 完成本地 VMCS 验证后调用，取消任何
    // 是这个时代的杰出条目，并恢复了其私人 EPT/MTF 状态。
    prepared.fetch_or(std::uint64_t{1} << cpu, std::memory_order_release);
    return Result::Ok;
}
Result Coordinator::CommitResume() noexcept {
    if (CurrentState() != State::PreparingResume) return Result::InvalidState;
    if (corrupt.load(std::memory_order_acquire)) {
        current.store(State::IntegrityFailure, std::memory_order_release);
        return Result::IntegrityFailure;
    }
    if (captureInFlight.load(std::memory_order_acquire)) return Result::WaitingForCpus;
    // 超时交会释放未等待而已停放的 CPU
    // 为无法访问的 CPU 做好准备。还需要每个人的心跳
    // 在允许新纪元/报告 RunningVerified 之前预计为 CPU。
    const auto required = stopped.load(std::memory_order_acquire);
    resumeBarrier.store(required, std::memory_order_release);
    if ((prepared.load(std::memory_order_acquire) & required) != required) return Result::WaitingForCpus;
    auto preparing = State::PreparingResume;
    return current.compare_exchange_strong(preparing, State::Released, std::memory_order_acq_rel) ?
        Result::Ok : Result::IntegrityFailure;
}
Result Coordinator::CpuResumed(unsigned cpu, std::uint64_t stopEpoch) noexcept {
    if (!ValidCpu(cpu)) return Result::InvalidCpu;
    if (stopEpoch != Epoch()) return Result::StaleEpoch;
    if (CurrentState() != State::Released) return Result::InvalidState;
    // 适配器确认是后续来宾心跳，而不仅仅是
    // 尝试 VMRESUME。 VM 进入失败会调用 MarkContextCorrupt。
    resumed.fetch_or(std::uint64_t{1} << cpu, std::memory_order_release);
    return Result::Ok;
}
Result Coordinator::BeginStep(unsigned cpu, std::uint64_t now, std::uint64_t budget) noexcept {
    if (!ValidCpu(cpu)) return Result::InvalidCpu;
    if (CurrentState() != State::Stopped || stopped.load(std::memory_order_acquire) != expected)
        return Result::InvalidState;
    if (captureInFlight.load(std::memory_order_acquire)) return Result::WaitingForCpus;
    if (corrupt.load(std::memory_order_acquire)) return Result::IntegrityFailure;
    if (now >= leaseDeadline.load(std::memory_order_acquire)) return Result::InvalidState;
    if (StepTicket() == UINT64_MAX) {
        current.store(State::IntegrityFailure, std::memory_order_release);
        return Result::IntegrityFailure;
    }
    stepCpu = cpu; outcome = StepOutcome::None;
    stepTicket.fetch_add(1, std::memory_order_release);
    stepDeadline = Deadline(now, budget);
    stopped.fetch_and(~(std::uint64_t{1} << cpu), std::memory_order_release);
    auto stoppedState = State::Stopped;
    return current.compare_exchange_strong(stoppedState, State::Stepping, std::memory_order_acq_rel) ?
        Result::Ok : Result::IntegrityFailure;
}
Result Coordinator::FinishStep(unsigned cpu, std::uint64_t stopEpoch, std::uint64_t ticket,
                               const CpuContext& context, StepOutcome stepOutcome) noexcept {
    if (!ValidCpu(cpu) || cpu != stepCpu) return Result::InvalidCpu;
    if (!LockCapture(cpu)) return Result::InvalidState;
    if (stopEpoch != Epoch() || ticket != StepTicket()) { UnlockCapture(cpu); return Result::StaleEpoch; }
    auto state = CurrentState();
    if (state != State::Stepping && state != State::StoppingStep) { UnlockCapture(cpu); return Result::InvalidState; }
    if (!context.complete) { UnlockCapture(cpu); return Result::IncompleteCapture; }
    if (stepOutcome == StepOutcome::None) { UnlockCapture(cpu); return Result::InvalidState; }
    const bool timedOut = state == State::StoppingStep;
    if (!current.compare_exchange_strong(state, State::CapturingStep, std::memory_order_acq_rel))
        { UnlockCapture(cpu); return Result::InvalidState; }
    StoreContext(cpu, context);
    stopped.fetch_or(std::uint64_t{1} << cpu, std::memory_order_release);
    outcome = timedOut ? StepOutcome::Timeout : stepOutcome;
    if (!resumeAfterStep.load(std::memory_order_acquire)) reason = StopReason::Step;
    contextRevision.fetch_add(1, std::memory_order_release);
    UnlockCapture(cpu);
    state = State::CapturingStep;
    return current.compare_exchange_strong(state, State::Stopped, std::memory_order_acq_rel) ?
        Result::Ok : Result::IntegrityFailure;
}
void Coordinator::KeyboardActivity(std::uint64_t now) noexcept {
    const auto next = Deadline(now, PauseLeaseUs);
    auto previous = leaseDeadline.load(std::memory_order_acquire);
    while (next > previous && !leaseDeadline.compare_exchange_weak(previous, next, std::memory_order_acq_rel)) {}
}
void Coordinator::MarkContextCorrupt(unsigned cpu) noexcept {
    if (ValidCpu(cpu)) corrupt.fetch_or(std::uint64_t{1} << cpu, std::memory_order_release);
    current.store(State::IntegrityFailure, std::memory_order_release);
}
StopSnapshot Coordinator::Snapshot() const noexcept {
    StopSnapshot snapshot;
    snapshot.state = CurrentState(); snapshot.epoch = Epoch();
    snapshot.contextRevision = contextRevision.load(std::memory_order_acquire);
    snapshot.stepTicket = StepTicket();
    snapshot.reason = reason.load(std::memory_order_acquire);
    snapshot.stepOutcome = outcome.load(std::memory_order_acquire);
    snapshot.stepCpu = stepCpu.load(std::memory_order_acquire);
    snapshot.expectedMask = expected;
    snapshot.stoppedMask = stopped.load(std::memory_order_acquire);
    snapshot.preparedMask = prepared.load(std::memory_order_acquire);
    snapshot.resumedMask = resumed.load(std::memory_order_acquire);
    snapshot.resumeBarrierMask = resumeBarrier.load(std::memory_order_acquire);
    snapshot.leaseDeadlineUs = leaseDeadline.load(std::memory_order_acquire);
    // 上下文槽是原子的，但只有完全停止/修订才可以声明
    // coherence. A query racing a step receives coherent=false.
    if (snapshot.state == State::Stopped && snapshot.stoppedMask == expected) {
        snapshot.firstCaptureUs = UINT64_MAX;
        snapshot.coherent = true;
        for (unsigned cpu = 0; cpu < cpuCount; ++cpu) {
            CpuContext context;
            if (!LoadContext(cpu, context)) { snapshot.coherent = false; break; }
            const auto tick = context.captureTimeUs;
            if (tick < snapshot.firstCaptureUs) snapshot.firstCaptureUs = tick;
            if (tick > snapshot.lastCaptureUs) snapshot.lastCaptureUs = tick;
        }
        snapshot.coherent = snapshot.coherent && CurrentState() == State::Stopped &&
            snapshot.epoch == Epoch() && snapshot.contextRevision == contextRevision.load(std::memory_order_acquire);
        if (!snapshot.coherent) { snapshot.firstCaptureUs = 0; snapshot.lastCaptureUs = 0; }
    }
    return snapshot;
}
bool Coordinator::CopyStoppedContext(unsigned cpu, CpuContext& context) const noexcept {
    if (!ValidCpu(cpu) || CurrentState() != State::Stopped ||
        stopped.load(std::memory_order_acquire) != expected) return false;
    const auto stopEpoch = Epoch(), revision = contextRevision.load(std::memory_order_acquire);
    if (!LoadContext(cpu, context)) return false;
    return CurrentState() == State::Stopped && stopEpoch == Epoch() &&
           revision == contextRevision.load(std::memory_order_acquire);
}
bool Coordinator::CpuMustStop(unsigned cpu) const noexcept {
    if (!ValidCpu(cpu)) return false;
    const auto state = CurrentState();
    return state == State::StopRequested || state == State::Stopped ||
           state == State::StoppingStep || state == State::CapturingStep ||
           (state == State::Stepping && cpu != stepCpu);
}
bool Coordinator::CpuMayStep(unsigned cpu) const noexcept {
    return ValidCpu(cpu) && CurrentState() == State::Stepping && cpu == stepCpu;
}
bool StepArbiter::Acquire(StepOwner requested) noexcept {
    if (requested == StepOwner::None) return false;
    auto empty = StepOwner::None;
    return owner.compare_exchange_strong(empty, requested, std::memory_order_acq_rel);
}
bool StepArbiter::Release(StepOwner expected) noexcept {
    if (expected == StepOwner::None) return false;
    return owner.compare_exchange_strong(expected, StepOwner::None, std::memory_order_acq_rel);
}
} // 命名空间 AegisNT::Monitor
