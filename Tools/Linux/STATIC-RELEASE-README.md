# AegisNT combined server: portable Linux x86_64

This Release executable uses fully static musl linkage. It does not require
the host's glibc, libstdc++, OpenSSL, SQLite or libcurl shared libraries.
It is intended for older x86_64 Linux installations, including Debian 10
(glibc 2.28). HTTP account/update service (8888) and TCP chat (1145) run in
one LicenseServer process with the existing protocols and configuration.

Stop the previous LicenseServer and Server processes before upgrading.
To update an existing installation, replace only its LicenseServer executable;
retain its LicenseServer.db, UpdateConfig.json and optional LatestVersion.txt.
Keep the original working directory when starting it, so it uses the same database.
The static executable ignores the shared libraries from older release packages.

For a new installation, extract the package and run:

```sh
cd bin
chmod +x LicenseServer
./LicenseServer
```

Configuration and LicenseServer.db are read/written in the working directory.
Ctrl+C or SIGTERM stops both listeners and closes chat connections. Startup
fails if either port is occupied. HTTPS update requests use the host's trusted
CA certificate bundle, normally /etc/ssl/certs/ca-certificates.crt. Install
ca-certificates if it is missing; TLS certificate verification stays enabled.

Verify the package after extraction from its top-level directory:

```sh
sha256sum -c SHA256SUMS
```

To rebuild with Alpine Linux 3.22 x86_64 / musl (also works in a chroot
inside WSL1):

```sh
apk add build-base cmake pkgconf binutils file python3 ca-certificates \
  curl-dev curl-static c-ares-dev openssl-dev openssl-libs-static \
  sqlite-dev sqlite-static nlohmann-json zlib-static brotli-static \
  zstd-static nghttp2-static libidn2-static libpsl-static libunistring-static
sh Tools/Linux/build-static.sh
```

The output is out/linux-unified-static-release.tar.gz. First-time CMake
configuration downloads pinned CPR and cpp-httplib archives and verifies
their SHA256 hashes. A Docker daemon and Hyper-V are not required.
BUILD-INFO.txt and BUILD-PACKAGES.txt record the toolchain and dependencies.

From the source repository, verify static linkage and run the full service
smoke test inside an empty runtime root without shared libraries:

```sh
sudo python3 Tools/Linux/static-smoke.py out/linux-unified-static-release
```
