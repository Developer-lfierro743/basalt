#!/bin/sh
# fetch-wasm-tools.sh — fetch a pinned, PREBUILT wasm-tools binary (Bytecode
# Alliance release tarball) into tools/bin/wasm-tools.
#
# Why: docs/wasm-gc-plan.md §3.3 chose `wasm-tools parse` as the WAT->wasm
# path for the Phase-B Wasm-GC backend. This box has no cargo/npm and no
# disk for source builds, so we pin a release binary (~25 MB) instead.
#
# Idempotent: if tools/bin/wasm-tools exists and reports the pinned version,
# the script exits 0 without touching the network.
#
# Usage: tools/fetch-wasm-tools.sh
# Env:   WASMTOOLS_VERSION  pinned release version (default 1.264.0, i.e.
#                           tag v1.264.0); accepts "1.264.0" or "v1.264.0".
set -eu

VERSION=${WASMTOOLS_VERSION:-1.264.0}
VERSION=${VERSION#v}   # allow "v1.264.0" as well as "1.264.0"
REPO=bytecodealliance/wasm-tools

SCRIPT_DIR=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
BIN_DIR="$SCRIPT_DIR/bin"
BIN_PATH="$BIN_DIR/wasm-tools"

die() {
    echo "fetch-wasm-tools: $*" >&2
    exit 1
}

# Idempotency: skip when present AND reporting the pinned version.
if [ -x "$BIN_PATH" ]; then
    have=$("$BIN_PATH" --version 2>/dev/null || true)
    case "$have" in
        *wasm-tools\ "$VERSION"*|*"$VERSION"*)
            echo "wasm-tools already installed: $have ($BIN_PATH)"
            exit 0
            ;;
    esac
    echo "fetch-wasm-tools: found $BIN_PATH but it reports '$have'," \
        "not version $VERSION; re-fetching" >&2
fi

# Pick the release asset for this machine (Linux only, like the rest of
# the repo's wasm tooling: node + clang wasm32).
ARCH=$(uname -m)
case "$ARCH" in
    x86_64|amd64)  ASSET_ARCH=x86_64 ;;
    aarch64|arm64) ASSET_ARCH=aarch64 ;;
    *) die "unsupported architecture '$ARCH': the pinned $REPO release" \
           "ships prebuilt x86_64-linux and aarch64-linux assets only" ;;
esac

fetch() { # $1=url $2=dest ; curl preferred, wget fallback
    if command -v curl >/dev/null 2>&1; then
        curl -fSL --retry 3 --connect-timeout 15 -o "$2" "$1"
    elif command -v wget >/dev/null 2>&1; then
        wget -q -O "$2" "$1"
    else
        die "need curl or wget on PATH to download from github.com"
    fi
}

command -v tar >/dev/null 2>&1 || die "need tar on PATH to unpack the release"
TMP=$(mktemp -d "${TMPDIR:-/tmp}/wasm-tools.XXXXXX")
trap 'rm -rf "$TMP"' EXIT INT TERM

BASE="https://github.com/$REPO/releases/download/v$VERSION"
# Releases currently ship .tar.gz; accept .tar.xz too in case a future pin
# switches compression.
fetch_ok=0
for EXT in tar.gz tar.xz; do
    URL="$BASE/wasm-tools-$VERSION-$ASSET_ARCH-linux.$EXT"
    echo "fetch-wasm-tools: downloading $URL" >&2
    if fetch "$URL" "$TMP/archive.$EXT"; then
        fetch_ok=1
        break
    fi
    echo "fetch-wasm-tools: could not download $URL" >&2
done
[ "$fetch_ok" -eq 1 ] || die "download failed for wasm-tools $VERSION" \
    "($ASSET_ARCH-linux). Offline, or no such release? Check" \
    "https://github.com/$REPO/releases (override with WASMTOOLS_VERSION=x.y.z)"

case "$EXT" in
    tar.gz) tar -xzf "$TMP/archive.$EXT" -C "$TMP" ;;
    tar.xz) tar -xJf "$TMP/archive.$EXT" -C "$TMP" ;;
esac

SRC=$(find "$TMP" -type f -name wasm-tools | head -n 1)
[ -n "$SRC" ] || die "no 'wasm-tools' binary found inside the archive"

mkdir -p "$BIN_DIR"
cp "$SRC" "$BIN_PATH"
chmod +x "$BIN_PATH"

"$BIN_PATH" --version
