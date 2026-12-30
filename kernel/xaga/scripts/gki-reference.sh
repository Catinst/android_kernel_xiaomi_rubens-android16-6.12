#!/bin/bash
# Build the official ACK reference without MediaTek config overlays or headers.
set -euo pipefail
WS=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)
KERNEL=$WS/kernel-6.12
OUT=${OUT:-$WS/out/gki-reference}
TAG=android16-6.12-2025-12_r1
REVISION=67fe3c9df146f5752b3cd5c69c8e0460221a8018
if [ "$(git -C "$KERNEL" rev-parse HEAD)" != "$REVISION" ]; then
  echo "ACK source must be at $TAG" >&2
  exit 1
fi
PATCH_DIR=$WS/kernel/xaga/scripts/patches
printf '%s  %s\n' \
  bb522ab346a66202a67802332941e418bfb051f16f52ff6bdf82c8ca656bf1e8 "$PATCH_DIR/memcomp-ack58.patch" \
  787cf4c277d96282541c14cc07d29f11d0366da0935d0f111e54fa449d79a818 "$PATCH_DIR/memcomp-fix1.patch" \
  0d4f858e6ea56ce13a262e84d0e8f1b653d833c3ad37656b54a87235e63c9c7f "$PATCH_DIR/memcomp-R4.patch" \
  | sha256sum -c -
PATCHES=(
  "$PATCH_DIR/memcomp-ack58.patch"
  "$PATCH_DIR/memcomp-fix1.patch"
  "$PATCH_DIR/memcomp-R4.patch"
  "$PATCH_DIR/libbpf-host-const.patch"
  "$PATCH_DIR/rubens-wdt-suspend.patch"
  "$PATCH_DIR/rubens-cpuinfo-hardware.patch"
  "$PATCH_DIR/rubens-soc-machine.patch"
)
verify_ack_tree() {
  (
    tmp=$(mktemp -d)
    trap 'rm -f -- "$tmp/index"; rmdir -- "$tmp"' EXIT
    export GIT_INDEX_FILE="$tmp/index"
    git -C "$KERNEL" read-tree HEAD
    for p in "${PATCHES[@]}"; do
      git -C "$KERNEL" apply --cached "$p"
    done
    git -C "$KERNEL" diff --exit-code --quiet
  )
}
if ! verify_ack_tree 2>/dev/null; then
  if [ -n "$(git -C "$KERNEL" status --porcelain)" ]; then
    echo "Unexpected ACK source modification before applying pinned patches" >&2
    git -C "$KERNEL" status --short >&2
    exit 1
  fi
  for p in "${PATCHES[@]}"; do
    git -C "$KERNEL" apply --check "$p"
    git -C "$KERNEL" apply "$p"
  done
  verify_ack_tree || {
    echo "ACK tree differs from pinned memcomp-R4 + rubens patch set" >&2
    exit 1
  }
fi
if [ "${1:-build}" = "verify-source" ]; then
  exit 0
fi
source "$WS/kernel/xaga/scripts/toolchain.sh"
# A caller's vendor build environment must not contaminate this reference.
unset KCONFIG_EXT_PREFIX DEVICE_MODULES_REL_DIR DEVICE_MODULES_PATH
unset DEVICE_MODULES_INCLUDE DEVCIE_MODULES_INCLUDE KCFLAGS KCPPFLAGS
unset KBUILD_EXTRA_SYMBOLS KBUILD_EXTMOD KBUILD_MODPOST_WARN
mkdir -p "$OUT"
KM=(make -C "$KERNEL" O="$OUT" ARCH=arm64 "LLVM=$LLVM" LLVM_IAS=1 "RUSTC=$RUSTC" "BINDGEN=$BINDGEN")
case "${1:-build}" in
  config) "${KM[@]}" gki_defconfig ;;
  build)
    [ -f "$OUT/.config" ] || "${KM[@]}" gki_defconfig
    if [ -f "$OUT/vmlinux" ] && [ "$(cat "$OUT/.xaga-gki-tools" 2>/dev/null || true)" != "$XAGA_TOOLCHAIN_ID" ]; then
      "${KM[@]}" clean
    fi
    "${KM[@]}" -j"${JOBS:-16}" Image modules
    printf '%s\n' "$XAGA_TOOLCHAIN_ID" > "$OUT/.xaga-gki-tools"
    ;;
  *) echo "Usage: $0 [verify-source|config|build]" >&2; exit 2 ;;
esac
