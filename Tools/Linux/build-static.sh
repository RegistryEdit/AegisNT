#!/bin/sh
set -eu

repo_dir=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
build_dir=${1:-$repo_dir/out/linux-static-build/cmake}
release_dir=${2:-$repo_dir/out/linux-unified-static-release}
jobs=${AEGISNT_BUILD_JOBS:-4}

if [ "$(uname -s)" != Linux ] || [ "$(uname -m)" != x86_64 ]; then
    echo 'Build this package with a Linux x86_64 musl toolchain.' >&2
    exit 1
fi
if ! ldd --version 2>&1 | grep -q musl; then
    echo 'Use Alpine/musl for a portable static build; the current toolchain uses glibc.' >&2
    exit 1
fi

set -- -S "$repo_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
    "-DCMAKE_INSTALL_PREFIX=$release_dir" -DAEGISNT_STATIC_LINUX=ON \
    -DAEGISNT_BUILD_LICENSE_SERVER=ON
if [ -n "${AEGISNT_HTTPLIB_SOURCE:-}" ]; then
    set -- "$@" "-DFETCHCONTENT_SOURCE_DIR_HTTPLIB=$AEGISNT_HTTPLIB_SOURCE"
fi
if [ -n "${AEGISNT_CPR_SOURCE:-}" ]; then
    set -- "$@" "-DFETCHCONTENT_SOURCE_DIR_CPR=$AEGISNT_CPR_SOURCE"
fi
cmake "$@"
cmake --build "$build_dir" --parallel "$jobs" --target LicenseServer
cmake --install "$build_dir" --component AegisNTServers --strip

binary=$release_dir/bin/LicenseServer
if readelf -l "$binary" | grep -q INTERP ||
    readelf -d "$binary" | grep -q NEEDED ||
    readelf --version-info "$binary" | grep -q 'GLIBC_'; then
    echo 'The executable still depends on a dynamic runtime; packaging aborted.' >&2
    exit 1
fi
file "$binary"

mkdir -p "$release_dir/licenses"
for dependency in cpr httplib; do
    case "$dependency" in
        cpr) source_dir=${AEGISNT_CPR_SOURCE:-$build_dir/_deps/cpr-src} ;;
        httplib) source_dir=${AEGISNT_HTTPLIB_SOURCE:-$build_dir/_deps/httplib-src} ;;
    esac
    cp "$source_dir/LICENSE" "$release_dir/licenses/$dependency.txt"
done
if [ -d /usr/share/licenses ]; then
    cp -R /usr/share/licenses/. "$release_dir/licenses/"
fi
: > "$release_dir/BUILD-PACKAGES.txt"
if command -v apk >/dev/null 2>&1; then
    apk info -vv > "$release_dir/BUILD-PACKAGES.txt"
    apk info --license > "$release_dir/licenses/ALPINE-PACKAGE-LICENSES.txt"
fi
if [ -f "$repo_dir/LicenseServer/LatestVersion.txt" ]; then
    cp "$repo_dir/LicenseServer/LatestVersion.txt" "$release_dir/bin/"
fi
cp "$repo_dir/Tools/Linux/STATIC-RELEASE-README.md" "$release_dir/README.md"
{
    printf 'Target: Linux x86_64\nConfiguration: Release, fully static musl\n'
    printf 'Services: HTTP 8888 + TCP chat 1145 (one process)\n'
    printf 'System glibc: not required\n'
    g++ --version | head -n 1
    cmake --version | head -n 1
    printf 'CPR: 1.10.5\ncpp-httplib: 0.14.3\n'
    printf 'Dynamic loader / NEEDED libraries / GLIBC symbols: none\n'
} > "$release_dir/BUILD-INFO.txt"
(
    cd "$release_dir"
    find bin licenses -type f -print | sort | xargs sha256sum > SHA256SUMS
    sha256sum README.md BUILD-INFO.txt BUILD-PACKAGES.txt >> SHA256SUMS
)
tar -C "$release_dir" -czf "$release_dir.tar.gz" .
printf 'Release: %s\nArchive: %s.tar.gz\n' "$release_dir" "$release_dir"
