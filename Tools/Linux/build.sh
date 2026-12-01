#!/usr/bin/env bash
set -euo pipefail

repo_dir="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../.." && pwd)"
build_dir="${1:-$repo_dir/out/linux-build/cmake}"
release_dir="${2:-$repo_dir/out/linux-unified-release}"
jobs="${AEGISNT_BUILD_JOBS:-4}"

if [[ "$(uname -s)" != Linux ]]; then
    echo 'Run this script inside Linux or WSL1.' >&2
    exit 1
fi

cmake -S "$repo_dir" -B "$build_dir" -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$release_dir" \
    -DAEGISNT_BUILD_LICENSE_SERVER=ON
cmake --build "$build_dir" --parallel "$jobs" --target LicenseServer
cmake --install "$build_dir" --component AegisNTServers --strip

mkdir -p "$release_dir/lib" "$release_dir/licenses"
# Bundle the runtime dependencies while retaining the host's glibc and loader.
for binary in "$release_dir/bin/LicenseServer"; do
    while IFS= read -r library; do
        case "$(basename -- "$library")" in
            libc.so.*|libm.so.*|libpthread.so.*|libdl.so.*|librt.so.*|libresolv.so.*|libutil.so.*|ld-linux*) continue ;;
        esac
        library_name="$(basename -- "$library")"
        destination="$release_dir/lib/$library_name"
        if [[ "$(readlink -f -- "$library")" != "$(readlink -f -- "$destination")" ]]; then
            cp -L -- "$library" "$destination"
        fi
        package="$(dpkg-query -S "/usr/lib/x86_64-linux-gnu/$library_name" \
            "/lib/x86_64-linux-gnu/$library_name" 2>/dev/null | sed -n '1s/: .*//p' || true)"
        package="${package%%:*}"
        if [[ -n "$package" && -f "/usr/share/doc/$package/copyright" ]]; then
            cp -- "/usr/share/doc/$package/copyright" "$release_dir/licenses/$package.txt"
        fi
    done < <(ldd "$binary" | awk '/=> \// {print $3}')
done
if [[ -f "$build_dir/_deps/cpr-src/LICENSE" ]]; then
    cp -- "$build_dir/_deps/cpr-src/LICENSE" "$release_dir/licenses/cpr.txt"
fi
if [[ -f /usr/share/doc/nlohmann-json3-dev/copyright ]]; then
    cp -- /usr/share/doc/nlohmann-json3-dev/copyright "$release_dir/licenses/nlohmann-json.txt"
fi
if [[ -d /usr/share/common-licenses ]]; then
    cp -r -- /usr/share/common-licenses "$release_dir/licenses/"
fi

if [[ -f "$repo_dir/LicenseServer/LatestVersion.txt" ]]; then
    cp -- "$repo_dir/LicenseServer/LatestVersion.txt" "$release_dir/bin/"
fi
cp -- "$repo_dir/Tools/Linux/RELEASE-README.md" "$release_dir/README.md"
{
    printf 'Target: Linux x86_64\nConfiguration: Release\nServices: HTTP 8888 + TCP chat 1145 (one process)\n'
    g++ --version | head -n 1
    cmake --version | head -n 1
    getconf GNU_LIBC_VERSION
    printf 'CPR: 1.10.5 (static, system libcurl)\n'
} > "$release_dir/BUILD-INFO.txt"
file "$release_dir/bin/LicenseServer"
(
    cd "$release_dir"
    find bin lib licenses -type f -print0 | sort -z | xargs -0 sha256sum > SHA256SUMS
)
tar -C "$release_dir" -czf "$release_dir.tar.gz" .
printf 'Release: %s\nArchive: %s.tar.gz\n' "$release_dir" "$release_dir"
