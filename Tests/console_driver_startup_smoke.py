"""Verify Console startup ordering with an in-memory driver service/IOCTL backend."""
import json
from pathlib import Path
import subprocess

import terminal_smoke as native_console


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "out" / "gui-startup-integration"
APP = OUT / "app"
EXE = APP / "GuiStartupIntegration.exe"
EPROCESS = "0XFFFF800012345000"
ETHREAD = "0XFFFF800067890000"


def Prepare(drivers, modules=False):
    fixture = OUT / "console-drivers"
    fixture.mkdir(parents=True, exist_ok=True)
    # Only the mocked service loader consumes this path; no kernel code is run.
    (fixture / "Ring0Core.sys").write_bytes(b"console startup fixture")
    (APP / "Data").mkdir(parents=True, exist_ok=True)
    config = {
        "Application": {"Language": "en_US", "ConsoleVisible": False},
        "Account": {"AutoLogin": False, "SaveCredentials": False},
        "Drivers": {"AutoLoad": drivers, "Paths": [str(fixture)]},
        "Modules": {"AutoLoad": modules, "Paths": []},
        "LicenseServer": {"Address": "http://127.0.0.1:1"},
    }
    (APP / "Data" / "Config.json").write_text(json.dumps(config), encoding="utf-8")


class DriverTerminal(native_console.Terminal):
    def __init__(self, report, integrated=False):
        args = [str(EXE), "--console-driver-startup", str(report)]
        args += ["--console-child"] if integrated else ["--skip-login"]
        options = {"stdin": subprocess.PIPE, "stdout": subprocess.PIPE,
                   "stderr": subprocess.PIPE} if integrated else {}
        self.process = subprocess.Popen(args, cwd=APP,
                                        creationflags=subprocess.CREATE_NEW_CONSOLE, **options)
        if integrated:
            packet = {"type": "session", "version": 1, "loggedIn": False, "user": "", "token": ""}
            self.process.stdin.write(json.dumps(packet).encode() + b"\n")
            self.process.stdin.flush()
        self.input = self.output = None
        self.attach(self.process.pid)

    def close(self):
        super().close()
        for stream in (self.process.stdin, self.process.stdout, self.process.stderr):
            if stream is not None:
                stream.close()


def Exercise(name, drivers, modules=False, integrated=False, early_exit=False):
    Prepare(drivers, modules)
    report_path = OUT / f"console-driver-{name}.json"
    report_path.unlink(missing_ok=True)
    terminal = DriverTerminal(report_path, integrated)
    try:
        # Attach immediately and queue commands before the mock loader's
        # 1.5-second delay completes. Do not visit ModuleManager.
        if not early_exit:
            terminal.send("use Task\r")
            if drivers or integrated:
                process_text = terminal.wait(EPROCESS, timeout=12)
                assert "EPROCESS" in process_text
            else:
                terminal.wait("EPROCESS", timeout=12)
                assert EPROCESS not in terminal.text()
            terminal.send("view thread\r")
            if drivers or integrated:
                terminal.wait("UserMode", timeout=12)
                # At the default console width the thread table may truncate
                # pointer cells; row details retain the complete values.
                terminal.send("detail 1\r")
                thread_text = terminal.wait(ETHREAD, timeout=12)
                assert "UserMode" in thread_text and "ETHREAD" in thread_text, thread_text[-3000:]
            else:
                terminal.wait("Thread enumeration failed (driver error 1062).", timeout=12)
                assert ETHREAD not in terminal.text()
        terminal.send("exit\r")
        assert terminal.process.wait(timeout=12) == 0
    finally:
        terminal.close()
    report = json.loads(report_path.read_text(encoding="utf-8"))
    assert report["passed"] and report["entry_exit_code"] == 0, report
    expected_loads = int(drivers and not integrated)
    assert report["driver_loads"] == report["driver_unloads"] == expected_loads, report
    assert report["driver_running"] == integrated, report
    if early_exit:
        assert report["process_queries"] == report["thread_queries"] == 0, report
    else:
        assert report["process_queries"] >= 1 and report["thread_queries"] >= 1, report
        if drivers or integrated:
            assert report["unavailable_queries"] == 0, report
        else:
            assert report["unavailable_queries"] >= 2, report
    print(f"PASS: {name} {report}")
    return report


def Run():
    results = [
        Exercise("autoload", True),
        Exercise("autoload-off", False),
        Exercise("modules-only", False, modules=True),
        Exercise("integrated", True, modules=True, integrated=True),
        Exercise("exit-during-load", True, early_exit=True),
    ]
    (OUT / "console-driver-results.json").write_text(json.dumps(results, indent=2), encoding="utf-8")


if __name__ == "__main__":
    Run()
