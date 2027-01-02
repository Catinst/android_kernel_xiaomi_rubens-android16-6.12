#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Compile the ISP7 RAW translators against the driver's own wire definitions."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
cam = root / "vendor/mediatek/kernel_modules/mtkcam/camsys/mt6895-camera"
raw = (cam / "mtk_cam-raw.c").read_text()
start = raw.index("struct mtk_cam_resource_sensor_v2 {")
end = raw.index("static int mtk_raw_get_ctrl(", start)
source = r"""
#include <assert.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <linux/v4l2-subdev.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
#define BUILD_BUG_ON(expr) _Static_assert(!(expr), #expr)
#include "mtk_camera-v4l2-controls.h"
""" + raw[start:end] + r"""
int main(void)
{
    struct v4l2_mbus_framefmt fmt = { .width = 4000, .height = 3000 };
    struct mtk_cam_resource v1;
    struct mtk_cam_resource_rubens r = {
        .sink_fmt = &fmt,
        .sensor_res = { .pixel_rate = 548000000 },
        .raw_res = { .strategy = 3, .raw_max = 2 },
        .hw_mode = 0x1122334455667788LL,
    };
    struct mtk_cam_resource_v2 v2 = {
        .sensor_res = { .width = 3264, .height = 2448 },
        .raw_res = { .hw_mode = 2 },
    };
    struct mtk_cam_resource_rubens before;

    assert(V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC == 0x9819e2);
    assert(sizeof(v1) == 80 && sizeof(r) == 88 && sizeof(v2) == 104);
    memset(r.tail, 0xa5, sizeof(r.tail));
    before = r;
    rubens_res_to_v1(&r, &v1);
    assert(v1.sink_fmt == &fmt && v1.sensor_res.pixel_rate == 548000000);
    assert(v1.raw_res.strategy == 3 && v1.raw_res.raw_max == 2);
    assert(v1.status == 0);

    v1.status = 0xff;
    v1.sink_fmt = NULL;
    v1.raw_res.pixel_mode = 1;
    v1.sensor_res.driver_buffered_pixel_rate = 440780213;
    rubens_res_update(&r, &v1);
    assert(r.sink_fmt == &fmt && r.hw_mode == before.hw_mode);
    assert(!memcmp(r.tail, before.tail, sizeof(r.tail)));
    assert(r.raw_res.pixel_mode == 1);
    assert(r.sensor_res.driver_buffered_pixel_rate == 440780213);

    mtk_cam_res_v2_to_v1(&v2, &v1, &fmt);
    assert(fmt.width == 3264 && fmt.height == 2448);
    v1.raw_res.pixel_mode = 2;
    mtk_cam_res_v1_to_v2(&v1, &fmt, &v2);
    assert(v2.raw_res.pixel_mode == 2 && v2.raw_res.hw_mode == 2);
}
"""

with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / "resource"
    subprocess.run(
        ["cc", "-std=gnu11", "-Wall", "-Werror", "-fsanitize=address,undefined",
         "-I", cam / "overlay/mtk-isp", "-I", cam.parents[1] / "include",
         "-x", "c", "-", "-o", binary],
        input=source, text=True, check=True,
    )
    subprocess.run([binary], check=True)
print("PASS: ISP7 RAW 80/88/104-byte layouts and resource conversions")
