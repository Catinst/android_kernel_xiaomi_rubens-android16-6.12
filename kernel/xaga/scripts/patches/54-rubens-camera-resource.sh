#!/bin/bash
# SPDX-License-Identifier: GPL-2.0
# Keep pointer-based ISP7 HALs compatible with the inline format layout.
set -euo pipefail
root=$(cd "$(dirname "${BASH_SOURCE[0]}")/../../../.." && pwd)
cd "$root"
file=vendor/mediatek/kernel_modules/mtkcam/camsys/mt6895-camera/mtk_cam-raw.c
if grep -q 'XAGA-PORT: rubens-camera-resource' "$file"; then
    echo "已打过补丁 54-rubens-camera-resource"
    exit 0
fi
git apply kernel/xaga/scripts/patches/54-rubens-camera-resource.patch
