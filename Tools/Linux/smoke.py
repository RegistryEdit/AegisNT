#!/usr/bin/env python3
"""Exercise the combined server, including startup failure and shutdown."""
import argparse
import hashlib
import http.client
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import tempfile
import time


def request(path, payload=None, token=None):
    connection = http.client.HTTPConnection("127.0.0.1", 8888, timeout=5)
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    try:
        connection.request("POST" if payload is not None else "GET", path,
                           json.dumps(payload) if payload is not None else None,
                           headers)
        response = connection.getresponse()
        body = response.read()
        return response.status, json.loads(body) if body else None
    finally:
        connection.close()


def receive_exact(connection, size):
    result = bytearray()
    while len(result) < size:
        chunk = connection.recv(size - len(result))
        if not chunk:
            raise RuntimeError("Chat connection closed unexpectedly")
        result.extend(chunk)
    return bytes(result)


def receive_type(connection, wanted):
    for _ in range(12):
        packet_type, size = struct.unpack("<II", receive_exact(connection, 8))
        assert size <= 1024 * 1024, size
        payload = receive_exact(connection, size)
        if packet_type == wanted:
            return payload
    raise AssertionError(f"Did not receive packet type {wanted}")


def send_packet(connection, packet_type, payload):
    connection.sendall(struct.pack("<II", packet_type, len(payload)) + payload)


def check_port_conflicts(binary, directory):
    for blocked_port, other_port in ((8888, 1145), (1145, 8888)):
        with socket.socket() as blocker:
            if os.name == "nt":
                blocker.setsockopt(socket.SOL_SOCKET, socket.SO_EXCLUSIVEADDRUSE, 1)
            blocker.bind(("0.0.0.0", blocked_port))
            blocker.listen()
            result = subprocess.run([str(binary)], cwd=directory,
                                    stdout=subprocess.PIPE,
                                    stderr=subprocess.STDOUT, timeout=5)
            assert result.returncode != 0, f"Startup succeeded with busy port {blocked_port}"
        with socket.socket() as probe:
            probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            probe.bind(("127.0.0.1", other_port))
    print("PASS Busy HTTP/chat ports: nonzero exit and no leftover listener")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("release", type=Path)
    args = parser.parse_args()
    binaries = args.release.resolve()
    if (binaries / "bin").is_dir():
        binaries /= "bin"
    binary_name = "LicenseServer.exe" if os.name == "nt" else "LicenseServer"
    # Fail before starting processes if the fixed production ports are busy.
    for port in (8888, 1145):
        with socket.socket() as probe:
            probe.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
            probe.bind(("127.0.0.1", port))

    processes = []
    logs = []
    with tempfile.TemporaryDirectory(prefix="aegisnt-linux-smoke-") as directory:
        try:
            for name in (binary_name,):
                log = open(Path(directory) / (name + ".stdout.log"), "w+")
                logs.append(log)
                processes.append(subprocess.Popen([str(binaries / name)],
                                                  cwd=directory, stdout=log,
                                                  stderr=subprocess.STDOUT))
            for attempt in range(100):
                assert all(process.poll() is None for process in processes), "Server exited"
                try:
                    status, _ = request("/QueryUserType")
                    if status == 401:
                        break
                except (OSError, http.client.HTTPException):
                    pass
                time.sleep(0.1)
            else:
                raise RuntimeError("LicenseServer did not become ready")

            status, body = request("/Login", {})
            assert status == 400 and not body["success"]
            password = hashlib.sha256(b"linux-build-smoke-password").hexdigest()
            user = {"UserName": "LinuxBuildSmoke", "Password": password}
            status, body = request("/Register", user)
            assert status == 200 and body["success"], (status, body)
            status, body = request("/Login", user)
            assert status == 200 and body["success"], (status, body)
            token = body["data"]["Token"]
            status, body = request("/QueryUserType", token=token)
            assert status == 200 and body["data"]["UserType"] == 0, (status, body)
            assert body["data"]["UserName"] == user["UserName"]
            print("PASS LicenseServer: HTTP startup, registration, login, signed-token query")

            with socket.create_connection(("127.0.0.1", 1145), timeout=5) as alice:
                send_packet(alice, 1, struct.pack("<i64s64s", 0, b"SmokeAlice", b"Test"))
                online = receive_type(alice, 2)
                assert struct.unpack_from("<i", online)[0] == 1
                with socket.create_connection(("127.0.0.1", 1145), timeout=5) as bob:
                    send_packet(bob, 1, struct.pack("<i64s64s", 0, b"SmokeBob", b"Test"))
                    online = receive_type(bob, 2)
                    assert struct.unpack_from("<i", online)[0] == 2
                    # The HTTP listener remains available while chat is active.
                    status, body = request("/QueryUserType", token=token)
                    assert status == 200 and body["success"], (status, body)
                    text = b"Linux chat build verified"
                    payload = struct.pack("<i64s64s1024s", 0, b"SmokeAlice", b"0", text)
                    send_packet(alice, 3, payload)
                    for connection in (alice, bob):
                        message = struct.unpack("<i64s64s1024s", receive_type(connection, 3))
                        assert message[3].split(b"\0", 1)[0] == text
            time.sleep(0.2)
            assert all(process.poll() is None for process in processes), "Server exited after clients disconnected"
            print("PASS Server: TCP handshake, online-user count, two-client broadcast")
            with socket.create_connection(("127.0.0.1", 1145), timeout=5) as pending:
                with socket.create_connection(("127.0.0.1", 1145), timeout=5) as active:
                    send_packet(active, 1, struct.pack("<i64s64s", 0, b"ShutdownSmoke", b"Test"))
                    receive_type(active, 2)
                    processes[0].terminate()
                    code = processes[0].wait(timeout=5)
                    if os.name != "nt":
                        assert code == 0, f"Ungraceful termination: {code}"
                    for connection in (active, pending):
                        try:
                            assert connection.recv(1) == b"", "Chat client stayed connected"
                        except ConnectionResetError:
                            if os.name != "nt":
                                raise
            print("PASS One-process shutdown: active and incomplete chat connections closed")
            check_port_conflicts(binaries / binary_name, directory)
        except BaseException:
            print("Process exit codes:", [(process.args[0], process.poll()) for process in processes])
            for log in logs:
                log.flush()
                log.seek(0)
                print(log.read())
            raise
        finally:
            for process in processes:
                if process.poll() is None:
                    process.terminate()
            for process in processes:
                try:
                    process.wait(timeout=5)
                except subprocess.TimeoutExpired:
                    process.kill()
                    process.wait()
            for log in logs:
                log.close()
    print("PASS Temporary processes and test database cleaned up")


if __name__ == "__main__":
    main()
