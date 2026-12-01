"""Exercise the production Console commands against an isolated child process."""
import ctypes as C
from ctypes import wintypes as W
import json
import subprocess
import sys
import time

from terminal_smoke import K, OUT, Terminal, prepare


class PowerThrottlingState(C.Structure):
    _fields_ = [("Version", W.DWORD), ("ControlMask", W.DWORD), ("StateMask", W.DWORD)]


K.OpenProcess.argtypes = [W.DWORD, W.BOOL, W.DWORD]
K.OpenProcess.restype = W.HANDLE
K.GetProcessInformation.argtypes = [W.HANDLE, C.c_int, W.LPVOID, W.DWORD]
K.GetPriorityClass.argtypes = [W.HANDLE]
K.GetPriorityClass.restype = W.DWORD


def QueryState(Process):
    State = PowerThrottlingState(1, 0, 0)
    if not K.GetProcessInformation(Process, 4, C.byref(State), C.sizeof(State)):
        raise C.WinError(C.get_last_error())
    return bool(State.ControlMask & State.StateMask & 1), K.GetPriorityClass(Process)


def WaitState(Process, Enabled):
    Deadline = time.monotonic() + 8
    Expected = (Enabled, 0x40 if Enabled else 0x20)
    while time.monotonic() < Deadline:
        if QueryState(Process) == Expected:
            return
        time.sleep(0.05)
    raise AssertionError(f"expected {Expected}, got {QueryState(Process)}")


def Run():
    prepare()
    Child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(120)"],
                             creationflags=subprocess.CREATE_NO_WINDOW)
    Process = K.OpenProcess(0x1000, False, Child.pid)
    if not Process:
        Child.terminate()
        raise C.WinError(C.get_last_error())
    Console = None
    try:
        Console = Terminal("--skip-login")
        Console.wait("Guest session ready (--skip-login)")
        Console.send("use Task\r")
        Console.wait("Efficiency mode")
        Console.send(f"efficiency on {Child.pid}\r")
        WaitState(Process, True)
        Console.wait("Efficiency mode updated for 1 of 1 process(es).")
        Console.send(f"efficiency off {Child.pid}\r")
        WaitState(Process, False)
        Console.send(f"efficiency toggle {Child.pid}\r")
        WaitState(Process, True)
        Console.send(f"efficiency toggle {Child.pid}\r")
        WaitState(Process, False)
        Console.send("efficiency invalid\r")
        Console.wait("Usage: efficiency [on|off|toggle] [pid...]")
        assert QueryState(Process) == (False, 0x20)
        Console.send(f"efficiency on {Child.pid} 4294967295\r")
        WaitState(Process, True)
        Console.wait("Efficiency mode updated for 1 of 2 process(es).")
        Console.wait("PID 4294967295: error")
        Console.send(f"efficiency off {Child.pid}\r")
        WaitState(Process, False)
        (OUT / "process-efficiency-results.json").write_text(
            json.dumps({"passed": True, "checks": ["column", "on/off", "toggle",
                       "invalid arguments", "partial batch failure"]}), encoding="utf-8")
        print("PASS: Console efficiency column, on/off/toggle and partial failures")
    finally:
        if Console:
            Console.close()
        K.CloseHandle(Process)
        Child.terminate()
        Child.wait(timeout=5)


if __name__ == "__main__":
    Run()
