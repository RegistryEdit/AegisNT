# AegisNT combined Linux server

Linux x86_64 Release build, produced on Ubuntu 22.04.5 with GCC 11.
Requires glibc 2.35 or newer. Runtime libraries other than glibc are bundled
in `lib/`; keep that directory beside `bin/`. HTTPS requests also require
the host's CA certificates (`sudo apt-get install ca-certificates`).

Extract the package, then start the combined server:

```sh
cd bin
./LicenseServer
```

The single LicenseServer process listens on HTTP port 8888 and TCP chat
port 1145. Existing client settings and both network protocols are unchanged.
Stop any older LicenseServer and Server processes before starting this build.
Ctrl+C or SIGTERM stops both listeners and closes active chat connections.
If either port is unavailable, the combined server exits with a nonzero code.

LicenseServer creates `LicenseServer.db` in its working directory. Configure
the update URL/password in `bin/UpdateConfig.json`; optionally place
`LatestVersion.txt` in the same working directory.
To migrate an existing deployment, retain its `LicenseServer.db`,
`UpdateConfig.json` and `LatestVersion.txt` in this working directory.

To verify the packaged files:

```sh
sha256sum -c SHA256SUMS
```

To rebuild from the source repository on Debian/Ubuntu:

```sh
sudo apt-get update
sudo apt-get install build-essential cmake pkg-config libssl-dev \
  libsqlite3-dev libcurl4-openssl-dev libcpp-httplib-dev \
  nlohmann-json3-dev ca-certificates
bash Tools/Linux/build.sh
```

The first build downloads the pinned CPR 1.10.5 source with a verified SHA256.
On Windows, this script can run in WSL1; Hyper-V and Docker are unnecessary.
