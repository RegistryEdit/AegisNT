"""Exercise real DLL discovery, autoload, calls, output and shutdown in Console."""
import json
from pathlib import Path
import subprocess
import time

import terminal_smoke as native_console


ROOT = Path(__file__).resolve().parents[1]
OUT = ROOT / "out" / "gui-startup-integration"
APP = OUT / "app"
EXE = APP / "GuiStartupIntegration.exe"
FIXTURE = OUT / "fixtures" / "StartupSlowModule.dll"


def Prepare(autoload, drivers):
    driver_path = OUT / "console-drivers"
    driver_path.mkdir(parents=True, exist_ok=True)
    (driver_path / "Ring0Core.sys").write_bytes(b"console startup fixture")
    (APP / "Data").mkdir(parents=True, exist_ok=True)
    config = {
        "Application": {"Language": "en_US", "ConsoleVisible": False},
        "Account": {"AutoLogin": False, "SaveCredentials": False},
        "Drivers": {"AutoLoad": drivers, "Paths": [str(driver_path)]},
        "Modules": {"AutoLoad": autoload, "Paths": [str(FIXTURE.parent)]},
        "LicenseServer": {"Address": "http://127.0.0.1:1"},
    }
    (APP / "Data" / "Config.json").write_text(json.dumps(config), encoding="utf-8")


class ModuleTerminal(native_console.Terminal):
    def __init__(self, report, block_runs=False):
        args = [str(EXE), "--console-module-startup", str(FIXTURE), str(report), "--skip-login"]
        if block_runs:
            args.append("--block-module-runs")
        self.process = subprocess.Popen(args, cwd=APP, creationflags=subprocess.CREATE_NEW_CONSOLE)
        self.input = self.output = None
        self.attach(self.process.pid)


def WaitOutput(terminal, marker):
    deadline = time.monotonic() + 8
    while time.monotonic() < deadline:
        # module-output prints a read-only snapshot; fetch it again when the
        # worker's next captured chunk has not arrived yet.
        terminal.send("module-output\r")
        try:
            return terminal.wait(marker, timeout=.6)
        except AssertionError:
            pass
    raise AssertionError(f"missing module output {marker!r}\n{terminal.text()[-4000:]}")


def Exercise(name, autoload=True, drivers=False, run_module=False, block_runs=False, early_exit=False):
    Prepare(autoload, drivers)
    report_path = OUT / f"console-module-{name}.json"
    report_path.unlink(missing_ok=True)
    terminal = ModuleTerminal(report_path, block_runs)
    try:
        if not early_exit:
            # Task is the first page: the counter recorded by its backend
            # proves that startup loaded the DLL without ModuleManager.
            terminal.send("use Task\r")
            terminal.wait("EPROCESS", timeout=12)
            if run_module:
                terminal.send("use ModuleRun\r")
                terminal.wait("Startup Slow Fixture")
                terminal.wait("TEST_VALUE")
                terminal.send("check\r")
                WaitOutput(terminal, "Compatibility check passed.")
                terminal.send("run run\r")
                terminal.wait("Module execution started.")
                WaitOutput(terminal, "StartupFixture Run started")
                if not block_runs:
                    WaitOutput(terminal, "StartupFixture Run finished")
                    WaitOutput(terminal, "Finished: OK")
        terminal.send("exit\r")
        assert terminal.process.wait(timeout=12) == 0
    finally:
        terminal.close()
    report = json.loads(report_path.read_text(encoding="utf-8"))
    assert report["passed"] and report["dll_unloaded"], report
    assert report["fixture_creations"] == report["fixture_destructions"] == int(autoload), report
    assert report["run_starts"] == report["run_finishes"] == int(run_module), report
    assert report["destroyed_while_running"] == 0, report
    assert report["driver_loads"] == report["driver_unloads"] == int(drivers), report
    if not early_exit:
        assert report["instances_at_first_task_query"] == int(autoload), report
    if block_runs:
        assert report["stop_calls"] >= 1, report
    print(f"PASS: DLL {name} {report}")
    return report


def Run():
    results = [
        Exercise("autoload-and-run", run_module=True),
        Exercise("autoload-off", autoload=False),
        Exercise("drivers-and-dll", drivers=True, run_module=True),
        Exercise("exit-during-constructor", early_exit=True),
        Exercise("exit-during-run", run_module=True, block_runs=True),
    ]
    (OUT / "console-module-results.json").write_text(json.dumps(results, indent=2), encoding="utf-8")


if __name__ == "__main__":
    Run()
