#!/usr/bin/env bash
set -euo pipefail

# Build Linux AMD64 static libraries for github.com/hoansdz/autolang-compiler.
# Run inside Ubuntu 22.04 (glibc 2.35) to keep compatibility with Debian Bookworm
# and newer distributions (no __isoc23_* symbols).

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "${SCRIPT_DIR}/../../.." && pwd)"
BUILD_DIR="${BUILD_DIR:-${REPO_ROOT}/build-go-linux-amd64}"
OUT_DIR="${OUT_DIR:-${REPO_ROOT}/release/golang/autolang/libs/linux_amd64}"
PARALLEL="${PARALLEL:-2}"

echo "=== Toolchain ==="
ldd --version | head -n 1
gcc --version | head -n 1
g++ --version | head -n 1
cmake --version | head -n 1

cmake -S "${REPO_ROOT}" -B "${BUILD_DIR}" -G "Ninja" \
  -DCMAKE_BUILD_TYPE=Release \
  -DFETCHCONTENT_UPDATES_DISCONNECTED=OFF \
  -DCURL_USE_OPENSSL=OFF \
  -DCURL_ZLIB=OFF \
  -DUSE_LIBIDN2=OFF \
  -DCURL_USE_LIBPSL=OFF \
  -DCURL_USE_LIBSSH2=OFF \
  -DCURL_BROTLI=OFF \
  -DCURL_ZSTD=OFF

cmake --build "${BUILD_DIR}" --config Release --target autolang_cabi --parallel "${PARALLEL}"

mkdir -p "${OUT_DIR}"
cp "${BUILD_DIR}/libautolang_cabi.a" "${OUT_DIR}/"
cp "${BUILD_DIR}/libautolang_lib.a" "${OUT_DIR}/"
cp "${BUILD_DIR}/_deps/curl-build/lib/libcurl.a" "${OUT_DIR}/"

echo "=== Verifying no __isoc23 symbol references ==="
if nm -u "${OUT_DIR}"/*.a | grep '__isoc23'; then
  echo "ERROR: Found __isoc23 references in ${OUT_DIR}" >&2
  exit 1
fi
echo "OK: No __isoc23 symbol references found."

echo "=== GLIBC / GLIBCXX / CXXABI references ==="
nm -u "${OUT_DIR}"/*.a \
  | grep -oE '(GLIBC|GLIBCXX|CXXABI)_[0-9]+(\.[0-9]+)*' \
  | sort -uV || true

echo "=== Running Go tests ==="
(
  cd "${REPO_ROOT}/release/golang/autolang"
  CGO_ENABLED=1 go test -v ./...
)
