# Local full-stop monitor mechanisms

This directory contains independently testable mechanisms for the Intel x64
local full-stop debugger. The breakpoint/DR/step engine is compiled into the
existing `Ring0Core.sys` and has dispatch seams in the existing VT engine; no
second hypervisor or new driver is introduced. The other four mechanism units
use C++20; `BreakpointEngine` also supports the driver's C++14 build.

**The integrated code does not yet arm breakpoints, stop Windows, program a GPU,
or take ownership of a USB controller.** The driver exposes readiness and staged
breakpoint configuration, but `PREPARE`, `ARM`, pause and execution commands
return `STATUS_NOT_SUPPORTED`. The Debuger service must leave the local
full-stop connection unavailable while these proofs are missing. Passing the
tests below proves model/dispatcher behavior, not working GTX 1060 scanout,
shared-xHCI handoff or a hardware-validated all-stop debugger.

## Files and implemented behavior

| File | Behavior |
| --- | --- |
| `MonitorCore` | Fail-closed readiness requirements; stop epoch and expected CPU mask; complete-capture ACK; cancellation; restore preparation/commit/guest-heartbeat barriers; selected-CPU step ticket and timeout; five-minute lease; terminal context-corruption state; coherent context query; MTF ownership arbiter. |
| `GuestMemory` | Bounded, resident-RAM-only physical reads and four-level x64 guest page-table walking; PCID, canonical addresses, 4 KiB/2 MiB/1 GiB mappings, large-page PAT; explicit partial results and faults. |
| `X64Unwind` | PE32+ AMD64 exception-directory validation and bounded standard unwind from `.pdata/.xdata`; v1 integer unwind operations, partial prologues, supported epilogues, chained unwind, machine frames and leaf returns. It never scans stack words for plausible addresses. |
| `RootConsole` | Bounded drawing to an already validated 32-bit linear framebuffer; built-in 5x7 font and four text panes; USB HID boot-keyboard report decoding and OD shortcuts; shared-xHCI handoff state/proof guard. The guard issues no MMIO and is not a USB controller driver. |
| `BreakpointEngine::BreakpointTable` | Fixed 64-record configuration catalog, non-reused IDs, address/length validation, generation-bound software mappings, transactional 4 KiB execution-shadow composition, native `0xCC` rejection, per-breakpoint suppression, and owned `INT3/#BP` matching. Sixty-four configuration records do not mean sixty-four hardware slots. |
| `BreakpointEngine::DebugRegisterFile` | Guest DR0–DR3/DR6/DR7 image and exactly four architectural comparator leases per CPU; execute/write/read-write encodings, guest-slot conflict revocation, MOV-DR privilege/GD/DE handling and guest/debugger hit separation. There is no x86 read-only comparator mode. |
| `BreakpointEngine::InstructionStep` | Epoch/ticket/RIP-bound step obligations; merges EPT restore, INT3 rearm and user-step reasons, ignores pre-execution/interruption notifications and distinguishes retirement, fault and cancellation. |
| `Drivers/Ring0Core/Impl/AegisCore/Vt/VtDebugger.cpp` | Versioned query/command ABI, staged catalog and fail-closed activation; existing VT dispatch hooks for MOV-DR, owned exceptions, MTF, emulated instruction retirement, guest-entry DR image and shutdown. Dispatch tests exercise this production source against mock VMCS/DR state. |

There are no Windows, Qt, DbgHelp, heap allocation, filesystem, networking,
thread scheduling or locking API calls in the five portable implementation units.
Atomic CPU state/masks have compile-time lock-free checks. Resource allocation,
construction, image metadata validation and physical mapping belong to a
preparation phase while Windows is running. Callback implementations and the
eventual root entry/exit assembly must satisfy the same dependency contract.

## Shared VT integration and current ABI

`Drivers/Ring0Core/Include/Protocol/VtDebugger.h` is the shared version-1 ABI.
`IOCTL_VT_DEBUGGER_QUERY` is `0x80002274` and takes an 8-byte query.
`IOCTL_VT_DEBUGGER_COMMAND` is `0x80002278` and takes a 96-byte command. Both
return a 2,280-byte snapshot. Valid command transport returns success even when
the application command is rejected: consumers must inspect signed
`LastStatus`, `MissingProofs`, `State` and each breakpoint's state. An invalid
input/output buffer can instead fail the IOCTL itself.

Query first and retain `SessionGeneration` for commands. Setting, removing and
enabling breakpoints only modifies the inactive, mutex-serialized catalog;
every returned breakpoint remains `VT_DEBUGGER_BREAKPOINT_STAGED`. `DISARM`
clears that catalog and advances the session generation. No capture is claimed:
`CoherentContext`, `StopEpoch`, `ContextRevision`, `StoppedCpuMask` and register
values remain zero. The `Implemented` bits describe compiled mechanisms, not
capability to arm or an installed breakpoint.

The driver has no production transition setting its active flag. Existing VT
initialization therefore retains its original controls. Inactive debugger hooks
leave the existing EPT/VM-exit behavior unchanged. The query derives only the
active-VT prerequisite from existing counters; root isolation, full CPU state,
rendezvous, current scanout ownership, shared USB, breakpoint publication and a
root clock remain explicit missing proofs.

The software breakpoint model composes actual `0xCC` bytes in an execution
shadow and accepts only a matching vector-3 software exception at the VM-exit
instruction RIP. It never reports an EPT access violation as a software
breakpoint and never unconditionally subtracts one from RIP. Publishing the
shadow, propagating its generation to every CPU, preserving existing hooks,
remapping for one original instruction and safely rearming it are still adapter
obligations. No production code publishes these shadows yet.

Hardware leases use real DR encodings and only otherwise-unused slots. Guest
MOV-DR state remains separate; a guest enabling a leased comparator revokes
that lease instead of overwriting the guest watchpoint. Process-scoped hardware
leases are rejected because CR3/context-switch reprogramming is not integrated.
The inactive catalog can retain a requested CR3, but that is not an installed
lease. DR6 RTM/bus-lock behavior, mixed execution modes and complete save/restore
still require platform work and hardware validation.

The shared dispatcher keeps debugger-owned MTF from the legacy control-stripping
fallback. EPT restore avoids clearing a debugger-owned MTF. A pending step is
completed explicitly after an emulated instruction advances RIP, rather than
letting MTF stop after an extra guest instruction; fault injection is preserved
while cleanup obligations are processed. Stop and INT3-restoration callbacks
have no production implementation, so none of this is an all-stop path. The
portable coordinator's `StepArbiter` is not yet wired to the bridge's
`InstructionStep` or per-CPU command mailbox.

## Coordinator and adapter contract

`Prepare` must finish before the coordinator is published to other CPUs. It
accepts exactly one fixed processor group and 1–64 logical CPUs. The caller
supplies validated evidence in `Requirements`; default initialization rejects
arming. Each logical CPU, including both SMT siblings, retains one execution
stream and operates its own VMCS. The owner serializes `BeginStop`, `Poll`,
`BeginStep`, `BeginResume` and `CommitResume`. CPU ACK functions run concurrently
on the relevant CPUs. No method performs cross-CPU VMCS access.

For a stop, `CpuStopped(cpu, epoch, context)` publishes an ACK only when
`context.complete` is true. That flag is a **platform obligation** to have saved
all enabled XSTATE, original GPRs/control/debug state, VMCS interruptibility,
pending/vectoring events and descriptor/MSR state in CPU-private fixed storage.
The portable `CpuContext` contains the inspection subset; it is not the complete
VM-entry restoration image.

Only the complete expected mask can become `Stopped`. On a rendezvous timeout,
in-flight context publication must finish; the restore barrier then includes
the CPUs that actually parked. Missing CPUs do not prevent those parked CPUs
from being released. The coordinator nevertheless requires subsequent guest
heartbeats from **every expected CPU** before reporting `Running` or accepting
a new epoch. `Released` therefore means restore was committed, not that every
CPU has successfully resumed. A late CPU must observe the cancelled epoch,
restore its own saved state as needed, and continue rather than entering the
old parking loop. A failed VM-entry calls `MarkContextCorrupt`; it must not ACK
a successful heartbeat.

The capture-in-flight bitmap excludes concurrent writers to the same CPU slot
and prevents a cancelled generation from being reused before publication
finishes. A result code alone is not the CPU execution command: the adapter
checks the current state/epoch and `CpuMustStop` / `CpuMayStep` before its next
VM-entry or parking action.

Each step uses both the stop `epoch` and a monotonically increasing
`StepTicket()`. An ACK from an earlier step in the same stop epoch is rejected.
The selected CPU is removed from the stopped mask until `FinishStep` captures
it again. Emulated-instruction completion, exception-before-completion and
timeout are separate outcomes. A timeout requests recapture; it does not claim
that an executing CPU has already stopped. After lease expiry or console loss,
a pending step must be recaptured before restore can begin. Each CPU needs its
own `StepArbiter` shared by debugger stepping and existing EPT restoration.

`Snapshot` and `CopyStoppedContext` use lock-free atomic words with a sequence
counter and context revision, so an off-owner query cannot data-race a context
replacement. Only `Snapshot.coherent == true` with a complete stopped mask is a
coherent stopped snapshot. Non-coherent results carry no claimed capture-time
range. Consumers must retain the epoch/revision and reject late results.

The clock argument is an independently validated monotonic **microsecond**
counter, not a Windows timer. Five-minute lease renewal comes from meaningful
keyboard activity. Corrupt original context is terminal and retains diagnostics
for manual reset. Pausing Windows CPUs does not freeze DMA, SMM, device clocks
or remote timeout clocks.

## Memory and unwind limits

`GuestMemory` requires sorted non-overlapping RAM descriptors captured during
preparation and an exact physical-reader callback. It never accesses MMIO or
invokes a page fault to make a guest page resident. Reads are limited to 64 KiB.
The adapter must validate the CPU paging feature configuration. LA57 and
encrypted-address/C-bit layouts are unsupported; the current reader supports
ordinary four-level long-mode paging with a supplied 32–52-bit MAXPHYADDR.

`DescribePeModule` validates the entire sorted, non-overlapping runtime-function
index before it may be used. Serve this metadata from an immutable,
identity-validated preloaded cache. Serve stack bytes from the same stopped
generation as the integer context. Module identity includes base/image size,
timestamp and checksum; PDB GUID/age validation and symbol/source resolution
belong to the preparation/service layer.

The unwinder restores integer trace state, not SIMD/XSTATE for execution.
Unsupported unwind versions/operations, unsupported epilogues, dynamic function
tables, missing stack/image bytes, missing module identity, corrupt/cyclic
metadata and the frame budget produce explicit truncation results. Some
interrupt/trap/syscall transitions require additional Windows-specific frame
recognition; only frames represented by supported machine-frame metadata are
currently handled. No inferred or scanned return words are labeled standard
call-stack frames.

The framebuffer renderer requires proof for the current ownership generation,
current linear scanout, pixel masks, pitch, mapped length and restoration.
Historical GOP data and a mapped NVIDIA BAR are insufficient. The USB handoff
guard requires a captured controller/context/ring snapshot, pinned memory,
quiesced commands/endpoints and DMA fence evidence before granting ownership,
then matching controller/state proof and OS acknowledgment for restoration.
Real observation and controller operations remain the adapter's work.

## Remaining platform implementation

The following platform work remains; the presence of model/dispatch code does
not satisfy these requirements:

1. Independent root CR3/GDT/IDT/TSS/IST, root fault/NMI/MC handling and an audited
   entry/exit assembly path preserving complete enabled XSTATE and event state.
2. Periodic VMX preemption-timer rendezvous and per-CPU command/heartbeat
   mailboxes integrated with the driver and all existing VM-exit handlers.
3. Transactional software-breakpoint publication into the existing per-CPU EPT
   views, original-instruction mapping/rearm callbacks, cache/TLB invalidation,
   process-context DR lease installation and full coordinator/MTF arbitration.
   The shared dispatcher and portable models are present, but not an active
   installation or all-stop command loop.
4. Verified GTX 1060 proprietary-driver current scanout acquisition/restoration
   at the existing 2560×1440/180 Hz mode and a real shared Intel xHCI takeover,
   boot-keyboard polling and controller restoration adapter. The current HID
   topology is retained; the ASMedia controller is not substituted or dedicated
   to the debugger. No controller reset or device reconfiguration is attempted.
5. Prepared RAM/image/symbol caches, source identity validation, monitor command
   loop and IOCTL synchronization after Windows resumes.
6. Real all-CPU stop/resume/step, hardware fault-injection and device-recovery
   acceptance tests on supported configurations. The present VBS/hypervisor
   configuration has not been changed or validated for monitor operation.

`Requirements.rootDependencyAudit` must remain false until the complete platform
dependency closure, including compiler-emitted helpers and callbacks, has been
checked. The standalone compile below is a narrower language/dependency probe.

## Offline verification

From the repository root:

```powershell
.\Tests\run_debug_monitor_tests.cmd
.\Tests\run_vt_debugger_tests.cmd
python Tests/run_vt_exit_tests.py --out out/vt-debugger-exit-tests
python Tests/run_vt_ept_progress_tests.py
python Tests/run_vt_ept_hook_tests.py
```

The test executable runs synthetic RAM, PE metadata, framebuffer memory and
HID reports; it never enters VMX, loads a driver or accesses real hardware. The
suite includes simultaneous 64-CPU ACK publication, 40 capture/cancellation
races and an off-owner query thread during 400 context replacements. It then
compiles the four mechanism units with MSVC `/kernel /O2 /GS- /GR- /Zl /W4 /WX`
and saves the symbol inventory under
`out/debug-monitor-tests/root-contract/symbols.txt`. This does not constitute a
linked, loaded or hardware-verified monitor.

The separate breakpoint suite tests composition, mapping generations, native
INT3 rejection, DR slot limits/conflicts and instruction-step obligations. The
dispatch suite compiles the actual `VtDebugger.cpp` with mocked VMCS/DR access
and validates the fail-closed ABI, guest MOV-DR behavior, exception ownership,
MTF cleanup and exact emulated-instruction retirement. It also compiles the
portable breakpoint engine with `/kernel /W4 /WX`. The existing VT exit/EPT
suites retain their original assertions and run without VMX or real hardware.

A build-only integration check is available from the repository root:

```powershell
$env:AEGISNT_DRIVER_OUT = Join-Path (Get-Location) 'out\vt-debugger-driver'
.\build_driver_full.cmd --build-only
```

This produces an unsigned `Ring0Core.sys` and does not sign, deploy or load it.
It is a compile/link check, not acceptance evidence for any missing hardware
proof. Do not infer `ARM` readiness from the existence of this artifact.
