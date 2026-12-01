"""Exercise production login/console exits using only synthetic runtime assets.

The integration executable substitutes an in-memory driver backend. Its two
module stores each own the test DLL; reports are written after the real entry
point returns, before the test-only independent DLL reference is released.
"""
import json
from pathlib import Path
import subprocess

import terminal_smoke as native_console


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "out" / "gui-startup-integration"
APP = OUT / "app"
EXE = APP / "GuiStartupIntegration.exe"
FIXTURE = OUT / "fixtures" / "StartupSlowModule.dll"


def prepare():
    (APP / "Data").mkdir(parents=True, exist_ok=True)
    config = {
        "Application": {"Language": "en_US", "ConsoleVisible": False,
                        "Width": 1200, "Height": 800, "HotkeyToggleEnabled": False},
        "Account": {"AutoLogin": False, "SaveCredentials": False},
        "Drivers": {"AutoLoad": False, "Paths": []},
        "Modules": {"AutoLoad": False, "Paths": []},
        "Theme": {"BackgroundMaterial": 0, "EnablePageTransition": False},
        "LicenseServer": {"Address": "http://127.0.0.1:1"},
    }
    (APP / "Data" / "Config.json").write_text(json.dumps(config), encoding="utf-8")


def arguments(mode, report, *entry_arguments):
    return [str(EXE), mode, str(FIXTURE), str(report), *entry_arguments]


def read_report(path):
    report = json.loads(path.read_text(encoding="utf-8"))
    assert report["passed"] and report["fixture_creations"] == report["fixture_destructions"] == 2, report
    assert report["driver_unloads"] == 5 and report["real_driver_loads"] == 0, report
    return report


class CleanupTerminal(native_console.Terminal):
    def __init__(self, report, *entry_arguments):
        self.process = subprocess.Popen(arguments("--cleanup-console", report, *entry_arguments),
                                        cwd=APP, creationflags=subprocess.CREATE_NEW_CONSOLE)
        self.input = self.output = None
        self.attach(self.process.pid)


def run():
    prepare()
    reports = []
    login_report = OUT / "cleanup-login.json"
    process = subprocess.run(arguments("--cleanup-login", login_report), cwd=APP,
                             capture_output=True, text=True, timeout=15)
    assert process.returncode == 0, process.stderr
    reports.append(read_report(login_report))
    print("PASS: real GUI login cancellation cleans both runtime stores")

    window_report = OUT / "cleanup-main-window.json"
    process = subprocess.run(arguments("--cleanup-main-window", window_report), cwd=APP,
                             capture_output=True, text=True, timeout=20)
    assert process.returncode == 0, process.stderr
    report = read_report(window_report)
    assert report["main_window_shown"] and report["guest_session"], report
    reports.append(report)
    print("PASS: real guest main-window exit cleans both runtime stores")

    active_report = OUT / "cleanup-active-run.json"
    process = subprocess.run(arguments("--cleanup-active-run", active_report), cwd=APP,
                             capture_output=True, text=True, timeout=15)
    assert process.returncode == 0, process.stderr
    reports.append(read_report(active_report))
    print("PASS: cooperative module worker is joined before DLL destruction")

    queued_report = OUT / "cleanup-queued-run.json"
    process = subprocess.run(arguments("--cleanup-queued-run", queued_report), cwd=APP,
                             capture_output=True, text=True, timeout=15)
    assert process.returncode == 0, process.stderr
    reports.append(read_report(queued_report))
    print("PASS: queued module work is cancelled before Run starts")

    exit_report = OUT / "cleanup-console-exit.json"
    terminal = CleanupTerminal(exit_report, "--skip-login")
    try:
        terminal.wait("Guest session ready (--skip-login)")
        terminal.send("exit\r")
        assert terminal.process.wait(timeout=12) == 0
        reports.append(read_report(exit_report))
        print("PASS: real console exit cleans both runtime stores")
    finally:
        terminal.close()

    gate_report = OUT / "cleanup-console-gate-cancel.json"
    terminal = CleanupTerminal(gate_report)
    try:
        terminal.wait("Continue [guest]")
        terminal.send("q\r")
        assert terminal.process.wait(timeout=12) == 0
        reports.append(read_report(gate_report))
        print("PASS: real console login-gate cancellation cleans pre-shell assets")
    finally:
        terminal.close()

    attach_report = OUT / "cleanup-console-parent-attach.json"
    process = subprocess.run(arguments("--cleanup-console-early", attach_report, "--console-child"),
                             cwd=APP, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.PIPE, timeout=12)
    assert process.returncode == 0, process.stderr
    reports.append(read_report(attach_report))
    print("PASS: parent-pipe attach failure cleans pre-shell assets")

    poll_report = OUT / "cleanup-console-parent-poll.json"
    process = subprocess.run(arguments("--cleanup-console-early", poll_report, "--console-child"),
                             cwd=APP, input=b'{"type":"close"}\n', stdout=subprocess.PIPE,
                             stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NEW_CONSOLE, timeout=12)
    assert process.returncode == 0, process.stderr
    reports.append(read_report(poll_report))
    print("PASS: parent close packet cleans assets before the shell starts")

    ready_report = OUT / "cleanup-console-parent-ready-timeout.json"
    process = subprocess.Popen(arguments("--cleanup-console-early", ready_report, "--console-child"),
                               cwd=APP, stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                               stderr=subprocess.PIPE, creationflags=subprocess.CREATE_NEW_CONSOLE)
    try:
        # Keep the input pipe open without a session packet so this reaches
        # the production Ready() deadline rather than an EOF/Poll failure.
        assert process.wait(timeout=12) == 0
        reports.append(read_report(ready_report))
        print("PASS: parent-session readiness timeout cleans pre-shell assets")
    finally:
        if process.poll() is None:
            process.kill()
            process.wait(timeout=4)
        for stream in (process.stdin, process.stdout, process.stderr):
            if stream is not None:
                stream.close()

    (OUT / "cleanup-smoke-results.json").write_text(json.dumps(reports, ensure_ascii=False, indent=2), encoding="utf-8")


if __name__ == "__main__":
    run()
