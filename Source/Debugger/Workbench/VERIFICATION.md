# Debugger workbench verification — 2026-12-11

Implementation and checks were executed on Windows x64 with MSVC v145, Qt 6.7.3,
and QFluent. This record distinguishes test adapters, production integration,
driver compilation, and actual driver/hardware execution.

| Check | Result | Evidence in workspace |
| --- | --- | --- |
| Model + native fixture + QFluent UI | **438 checks passed** | `out/workbench-build.log` |
| Actual x64 and WOW64 target processes | Passed scan, write/undo, allocate/release, software breakpoint rearm, stepping, hardware writes, new-thread watch, log-only hits, pause/continue/detach | Same log; explicitly uses Windows test adapter |
| Production Qt / ImGui integration | **29 checks passed** | `out/workbench-production/memory-workbench-integration.json`, `out/workbench-integration.stdout.log` |
| Light / dark / Chinese UI | Passed; screenshots inspected, including corrected dark form captions | `out/workbench-production/memory-workbench-qt*.png`, `memory-workbench-imgui.png`, `memory-workbench-viewer-imgui.png` |
| Legacy analyzer UI | **447 checks passed** | `out/workbench-legacy-tests.log` (fake backend, offscreen) |
| Runtime language regression | **5009 assertions passed** | `out/workbench-language-tests.log` |
| VT breakpoint/DR/step models | **54 passed** | `out/workbench-vt-tests.log` (no hardware accessed) |
| Shared VT dispatch | **40 passed** | Same log (mock VMCS/DR) |
| Ring0Core driver build | Compiled and linked, unsigned; no deployment | `out/workbench-driver-build.log` |
| Production Ring0Core read/query probe | **Not passed**: service running, device open fails with Windows 577 | `WorkbenchTests.exe --driver-probe`; no service reload attempted |
| Static EXE / DLL | Both compiled and linked after final UI changes | `out/workbench-final-build.log`; `Bin/Static/AegisNT.exe`, `AegisNT.dll` |
| Ordinary MSBuild | Passed, including vendored dependencies and debugger runtime staging | `out/workbench-msbuild.log`, `out/workbench-msbuild/app/AegisNT.exe` |
| Static runtime probe | Passed QFluent/SVG resources, table arrows, Schannel TLS, NVIDIA OpenGL | `out/workbench-static-probe.log` |

The production UI integration explicitly disables driver/module auto-loading;
its report records `driversLoaded: 0` and `driverMemoryVerified: false`.

The latest EXE/DLL SHA-256 hashes are written to
`Bin/Static/Debugger/workbench-artifacts.json` when this verification record is staged.
The third-party manifest and original licenses are packaged under
`Bin/Static/Debugger/third-party/workbench`.

Remaining work means this is **not full Cheat Engine parity**:

- Production driver memory operations still need runtime acceptance after the
  current Windows 577 device-open failure is resolved.
- The VT backend has no process-scoped observation adapter; no hardware access
  observation or kernel full-stop acceptance is claimed.
- CE AA/Lua support is a documented subset. Cooperative `createThread`, limited
  FoundList materialization, and unsupported CE GUI/plugin APIs differ from CE.
- Structure editing is flat. Full nested/array structure editing and arbitrary
  frame unwinding for Step Out remain incomplete; the memory viewer shows raw stack words.

No source reset or unrelated cleanup was performed. `git diff --check` reports
one pre-existing trailing space in the unrelated authentication code at
`AegisNT.cpp:5608`. Extra downloaded dependency archives and an unused source copy
remain excluded from version control because cleanup was rejected by automatic
approval with reason `blocked by policy`.
