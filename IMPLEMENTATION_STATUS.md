# AegisNT implementation status

Updated 2026-11-08. Latest UI contract supersedes the earlier universal-toolbar/modal-selector plan.

- New operation selection follows the existing Task / Terminate layout.
- Monitor ETW/Kernel, process monitoring method, Disk settings and Snapshot Lab interval use inline ComboBox controls.
- Removed PageOperations, every injected Extended tools / Tasks and history entry, and the global task-history dialog.
- Restored 20 existing independent QDialog forms and their original layout/lifetime. Firewall form defaults are explicitly selected.
- Single-operation feedback uses notices and current-result details. Memory scan cancellation is on the originating page.
- New main-program identifiers follow PascalCase, including shared file protocol names. External API names and persisted schema keys retain their required spelling. Shared protocol ABI and numeric IOCTL values are unchanged.
- File methods, recovery, inspection, memory refinement/rollback, snapshot collections, module manifests, session fixes and TUI services remain implemented.

- Removed Monitor Event Archive controls and archive-only background capture.
- Expanded matching English/Chinese catalogs to 3,394 entries, bundled Qt Chinese translations, and repaired dynamic, multiline, tooltip, table-display and combo-box localization. Canonical parameters and raw data remain unchanged.
- Replaced generation-suffixed file APIs and telemetry/snapshot messages with purpose-based names. Monitor rules use the descriptive `Rules` key with legacy-key fallback.

Verification: Release x64 main and build-only driver passed; 4,157 localization assertions, 164 operation assertions, 12 snapshot assertions and isolated Chinese GUI startup passed. Production-layout fixtures and Chinese screenshots are recorded in `out/feature-expansion/verification.json`. Original dialog fixtures verify layout and closing only; they do not invoke OS-operation callbacks. Driver build-only does not sign, deploy or load a driver.

Pending: Windows 10 22H2 / Windows 11 24H2 VM execution of kernel deletion, service/WFP mutation and rollback matrix. See FEATURE_EXPANSION.md for current entry points and limits.
