"""Exercise LicenseServer with a disposable legacy database. Both service ports must be free."""
import argparse
import concurrent.futures
from contextlib import closing
import hashlib
import json
import os
from pathlib import Path
import secrets
import socket
import sqlite3
import subprocess
import tempfile
import time
from urllib import error, request


def call(path, body=None, token=None):
    headers = {"Content-Type": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    req = request.Request("http://127.0.0.1:8888" + path, headers=headers,
                          data=None if body is None else json.dumps(body).encode())
    try:
        response = request.urlopen(req, timeout=8)
    except error.HTTPError as exc:
        response = exc
    with response:
        data = response.read()
        return response.status, (json.loads(data) if response.headers.get_content_type() == "application/json" else data)


def check(label, condition):
    if not condition:
        raise AssertionError(label)
    print("PASS", label, flush=True)


def run(args, directory):
    db = directory / "LicenseServer.db"
    with closing(sqlite3.connect(db)) as connection, connection:
        connection.execute("CREATE TABLE Users(UserName TEXT PRIMARY KEY, UserType INT NOT NULL, PasswordHash TEXT NOT NULL)")
        connection.execute("INSERT INTO Users VALUES('legacy',0,'!setup')")
    for port in (8888, 1145):
        with socket.socket() as sock:
            sock.bind(("127.0.0.1", port))
    password = secrets.token_urlsafe(24)
    hashed = hashlib.sha256(password.encode()).hexdigest()
    proc = None

    def start(bootstrap):
        env = dict(os.environ)
        env.pop("AEGIS_ADMIN_PASSWORD", None)
        if bootstrap:
            env["AEGIS_ADMIN_PASSWORD"] = password
        child = subprocess.Popen([args.server], cwd=directory, env=env,
                                 stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        try:
            for _ in range(100):
                if child.poll() is not None:
                    raise RuntimeError("Test server exited before binding")
                try:
                    if call("/admin")[0] == 200:
                        return child
                except OSError:
                    pass
                time.sleep(0.1)
            raise TimeoutError("Test server startup")
        except BaseException:
            child.kill()
            child.wait()
            raise

    def login(name, **fields):
        return call("/Login", {"UserName": name, "Password": hashed, **fields})

    def client(name, expected, key=""):
        if args.launcher_client:
            reply = subprocess.run([args.launcher_client], cwd=directory,
                                   input=json.dumps({"user": name, "password": password, "key": key}),
                                   text=True, capture_output=True, timeout=15, check=True)
            check("launcher " + expected, reply.stdout.strip() == expected)

    def check_account_page(name, edition):
        if args.main_client:
            profile = {"user": name, "token": users[name]["Token"], "edition": edition}
            subprocess.run([args.main_client, "account"], cwd=directory,
                           input=json.dumps(profile), text=True, check=True, timeout=18)

    try:
        proc = start(True)
        check("administrator sign-in", login("RegistryEdit")[0] == 200)
        admin = login("RegistryEdit")[1]["data"]["Token"]
        for name in ("one", "two"):
            check("register " + name, call("/Register", {"UserName": name, "Password": hashed})[0] in (200, 201))
        users = {name: login(name)[1]["data"] for name in ("one", "two")}
        check("accounts start Standard", all(u["Edition"] == "standard" for u in users.values()))
        check("anonymous admin access denied", call("/Admin/Overview")[0] == 401)
        check("regular user cannot issue", call("/Admin/Issue", {}, users["one"]["Token"])[0] == 403)
        overview = call("/Admin/Overview", token=admin)[1]["data"]
        check("legacy user migrated", any(u["UserName"] == "legacy" and u["Edition"] == "standard" for u in overview["Users"]))
        check("title update", call("/Admin/Title", {"UserName": "one", "Title": "维护"}, admin)[0] == 200 and login("one")[1]["data"]["Title"] == "维护")
        def set_access(name, actor=admin, **changes):
            return call("/Admin/UserAccess", {"UserName": name, **changes}, actor)[0]

        check("user access editing requires an administrator",
              set_access("one", actor=None, Edition="premium") == 401 and
              set_access("one", actor=users["one"]["Token"], UserType=1) == 403)
        check("invalid and missing access changes are rejected",
              set_access("one", UserType=True) == 400 and
              set_access("one", Edition="unknown", UserType=1) == 400 and
              set_access("one") == 400 and set_access("missing", UserType=1) == 404 and
              login("one")[1]["data"]["UserType"] == 0)
        check("administrator can assign edition and role together", set_access("one", UserType=1, Edition="premium") == 200)
        promoted = login("one")[1]["data"]
        check("promoted account keeps its title and gets both changes",
              promoted["UserType"] == 1 and promoted["Edition"] == "premium" and promoted["Title"] == "维护")
        check("promotion requires a fresh administrator session",
              call("/Admin/Overview", token=users["one"]["Token"])[0] == 403 and
              call("/Admin/Overview", token=promoted["Token"])[0] == 200)
        check("built-in administrator and current administrator are protected",
              set_access("RegistryEdit", actor=promoted["Token"], UserType=0, Edition="premium") == 409 and
              set_access("one", actor=promoted["Token"], UserType=0) == 409 and
              login("RegistryEdit")[1]["data"]["Edition"] == "standard")
        legacy_role = {"AdminName": "one", "AdminPassword": hashed, "TargetUserName": "RegistryEdit", "NewUserType": 0}
        check("legacy role endpoint honors built-in administrator protection", call("/ChangeUserType", legacy_role)[0] == 409)
        check("demotion takes effect immediately and leaves edition unchanged",
              set_access("one", UserType=0) == 200 and
              call("/Admin/Overview", token=promoted["Token"])[0] == 403 and
              login("one")[1]["data"]["Edition"] == "premium")
        check("clearing an override restores the default without a card",
              set_access("one", Edition="license") == 200 and login("one")[1]["data"]["Edition"] == "standard")
        check("set override on existing database", set_access("legacy", Edition="premium") == 200)
        key = call("/Admin/Issue", {}, admin)[1]["data"]["CardKey"]
        with concurrent.futures.ThreadPoolExecutor(2) as pool:
            replies = list(pool.map(lambda name: call("/RedeemLicense", {"CardKey": key}, users[name]["Token"]), users))
        check("one successful concurrent redemption", sorted(r[0] for r in replies) == [200, 409])
        winner = next(name for name, reply in zip(users, replies) if reply[0] == 200)
        other = next(name for name in users if name != winner)
        profile = login(winner, CardKey=key)[1]["data"]
        check("same-account retry and admin role isolation", profile["Edition"] == "premium" and profile["UserType"] == 0)
        check("key cannot transfer accounts", login(other, CardKey=key)[0] == 409)
        check("Standard override takes precedence without revoking a redeemed card",
              set_access(winner, Edition="standard") == 200 and
              call("/QueryUserType", token=users[winner]["Token"])[1]["data"]["Edition"] == "standard" and
              call("/RedeemLicense", {"CardKey": key}, users[winner]["Token"])[0] == 409)
        check("returning to follow-license restores redeemed Premium",
              set_access(winner, Edition="license") == 200 and login(winner)[1]["data"]["Edition"] == "premium")
        client(winner, "Premium edition")
        check_account_page(winner, "premium")
        state = call("/Admin/Overview", token=admin)[1]["data"]
        check("no plaintext key in admin listing or database", key not in json.dumps(state) and key.encode() not in db.read_bytes())
        proc.terminate()
        proc.wait(timeout=10)
        proc = start(False)
        overview = call("/Admin/Overview", token=admin)[1]["data"]
        check("manual edition survives restart",
              any(u["UserName"] == "legacy" and u["EditionOverride"] == "premium" and u["Edition"] == "premium"
                  for u in overview["Users"]))
        check("upgrade and token survive restart", call("/QueryUserType", token=users[winner]["Token"])[1]["data"]["Edition"] == "premium")
        check("revocation", call("/Admin/Revoke", {"Id": state["Cards"][0]["Id"]}, admin)[0] == 200)
        check("revocation removes premium", call("/QueryUserType", token=users[winner]["Token"])[1]["data"]["Edition"] == "standard")
        check("revoked key rejected", login(winner, CardKey=key)[0] == 409)
        client(winner, "Standard edition")
        check_account_page(winner, "standard")
        second = call("/Admin/Issue", {}, admin)[1]["data"]["CardKey"]
        if args.launcher_client:
            client(other, "Premium edition", second)
        else:
            check("optional key at sign-in", login(other, CardKey=second)[0] == 200)
        check("main and launcher see same edition", login(other)[1]["data"]["Edition"] == "premium")
        new_account = {"UserName": "created-by-admin", "Password": hashed}
        delete_account = {"UserName": new_account["UserName"]}
        check("user creation and deletion require an administrator",
              call("/Admin/CreateUser", new_account)[0] == 401 and
              call("/Admin/CreateUser", new_account, users["one"]["Token"])[0] == 403 and
              call("/Admin/DeleteUser", delete_account, users["one"]["Token"])[0] == 403)
        check("creation validates the submitted digest",
              call("/Admin/CreateUser", {**new_account, "Password": "not-a-digest"}, admin)[0] == 400)
        check("administrator can create a regular account, but not duplicate it",
              call("/Admin/CreateUser", new_account, admin)[0] == 201 and
              call("/Admin/CreateUser", new_account, admin)[0] == 409)
        created = login(new_account["UserName"])[1]["data"]
        check("created account can sign in with default access", created["UserType"] == 0 and created["Edition"] == "standard")
        check("administrator accounts are protected from self-deletion and built-in account deletion",
              call("/Admin/DeleteUser", {"UserName": "RegistryEdit"}, admin)[0] == 409 and
              set_access(new_account["UserName"], UserType=1) == 200)
        created_admin = login(new_account["UserName"])[1]["data"]["Token"]
        check("another administrator cannot delete the built-in account or themself",
              call("/Admin/DeleteUser", {"UserName": "RegistryEdit"}, created_admin)[0] == 409 and
              call("/Admin/DeleteUser", delete_account, created_admin)[0] == 409)
        deletion_key = call("/Admin/Issue", {}, admin)[1]["data"]["CardKey"]
        check("prepare redeemed card and override for deletion",
              call("/RedeemLicense", {"CardKey": deletion_key}, created_admin)[0] == 200 and
              set_access(new_account["UserName"], Edition="premium") == 200)
        check("delete removes access and invalidates the signed session",
              call("/Admin/DeleteUser", delete_account, admin)[0] == 200 and
              call("/Admin/DeleteUser", delete_account, admin)[0] == 404 and
              login(new_account["UserName"])[0] == 401 and
              call("/QueryUserType", token=created_admin)[0] == 401 and
              call("/Admin/Overview", token=created_admin)[0] == 401)
        check("retired username cannot be re-registered or recreated",
              call("/Register", new_account)[0] == 409 and call("/Admin/CreateUser", new_account, admin)[0] == 409)
        final_overview = call("/Admin/Overview", token=admin)[1]["data"]
        check("deleted account no longer listed and its card history is retained",
              not any(user["UserName"] == new_account["UserName"] for user in final_overview["Users"]) and
              any(card["RedeemedBy"] == new_account["UserName"] and card["Revoked"] for card in final_overview["Cards"]))
        with closing(sqlite3.connect(db)) as connection:
            events = connection.execute("SELECT Operation FROM OperationLogs WHERE TargetUser='one' AND Success=1").fetchall()
            lifecycle = connection.execute("SELECT Operation FROM OperationLogs WHERE TargetUser=? AND Success=1", (new_account["UserName"],)).fetchall()
            override = connection.execute("SELECT Premium FROM AccountEditionOverrides WHERE UserName=?", (new_account["UserName"],)).fetchone()
        check("edition and role changes are audited", {"ChangeUserType", "SetUserEdition:premium"} <= {event[0] for event in events})
        check("creation and deletion are audited and deletion removes the edition override",
              {"CreateUser", "DeleteUser"} <= {event[0] for event in lifecycle} and override is None)
        if args.workspace_client:
            def workspace(user, premium, **fields):
                fixture = {"user": user, "password": password, "premium": premium, **fields}
                subprocess.run([args.workspace_client, "--workspace-account"], cwd=directory,
                               input=json.dumps(fixture), text=True, check=True, timeout=40)
            workspace("RegistryEdit", False, admin=True)
            workspace(winner, False)
            fresh = call("/Admin/Issue", {}, admin)[1]["data"]["CardKey"]
            workspace(winner, True, key=fresh)
            check("workspace redemption persisted", login(winner)[1]["data"]["Edition"] == "premium")
        if args.browser_check:
            subprocess.run(["node", args.browser_check], env={**os.environ, "FIXTURE_PASSWORD": password}, check=True, timeout=55)
    finally:
        if proc and proc.poll() is None:
            proc.terminate()
            proc.wait(timeout=10)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("server", type=lambda s: str(Path(s).resolve()))
    parser.add_argument("--launcher-client", type=lambda s: str(Path(s).resolve()))
    parser.add_argument("--main-client", type=lambda s: str(Path(s).resolve()))
    parser.add_argument("--workspace-client", type=lambda s: str(Path(s).resolve()))
    parser.add_argument("--browser-check", type=lambda s: str(Path(s).resolve()))
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        run(args, Path(tmp))
