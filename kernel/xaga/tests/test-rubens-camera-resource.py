#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0
"""Exercise RAW control dispatch and wire conversions without camera hardware."""
from pathlib import Path
import subprocess
import tempfile

root = Path(__file__).resolve().parents[3]
cam = root / "vendor/mediatek/kernel_modules/mtkcam/camsys/mt6895-camera"
raw = (cam / "mtk_cam-raw.c").read_text()


def section(start, end):
    pos = raw.index(start)
    return raw[pos:raw.index(end, pos)]


config = section("static struct v4l2_ctrl_config cfg_res_ctrl =", "};")
assert "V4L2_CTRL_TYPE_U8" in config and "V4L2_CTRL_FLAG_DYNAMIC_ARRAY" in config
assert "sizeof(struct mtk_raw_res_104)" in config
source = r"""
#include <assert.h>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#include <linux/v4l2-subdev.h>
typedef uint8_t u8;
typedef uint32_t u32;
typedef uint64_t u64;
typedef int64_t s64;
#include "mtk_camera-v4l2-controls.h"

struct mtk_cam_resource_config {
    struct v4l2_fract interval;
    struct v4l2_mbus_framefmt sink_fmt;
};
struct mtk_raw_pipeline {
    struct mtk_cam_resource_config res_config;
    struct mtk_cam_resource user_res;
    struct { bool entity; } subdev;
    s64 hw_mode;
};
struct v4l2_ctrl {
    struct mtk_raw_pipeline *handler;
    struct { void *p; } p_new;
    u32 elems, new_elems;
};
#define mtk_cam_ctrl_handler_to_raw_pipeline(h) (h)
#define media_entity_is_streaming(e) (*(e))
enum { RESOURCE_STRATEGY_QRP = 3, RESOURCE_STRATEGY_NUMBER = 4 };

static int mtk_cam_raw_res_store(struct mtk_raw_pipeline *p, struct mtk_cam_resource *r)
{
    r->raw_res.raw_min = 1;
    return 0;
}
static int mtk_cam_res_copy_fmt_from_user(struct mtk_raw_pipeline *p,
        struct mtk_cam_resource *r, struct v4l2_mbus_framefmt *fmt)
{
    if (!r->sink_fmt)
        return -EINVAL;
    *fmt = *r->sink_fmt;
    return 0;
}
static int mtk_cam_raw_try_res_ctrl(struct mtk_raw_pipeline *p,
        struct mtk_cam_resource *r, struct mtk_cam_resource_config *cfg,
        struct v4l2_mbus_framefmt *fmt)
{
    assert(fmt->width == 4000 && fmt->height == 3000 && fmt->code == 42);
    if (cfg != &p->res_config)
        assert(cfg->interval.denominator == 30);
    assert(r->sensor_res.pixel_rate == 548000000);
    r->raw_res.pixel_mode = 2;
    r->sensor_res.driver_buffered_pixel_rate = 440780213;
    return 0;
}
""" + section("struct mtk_raw_res_88 {", "static int mtk_raw_get_ctrl(") + section(
    "static int mtk_cam_raw_res_ctrl(", "static int mtk_raw_set_res_ctrl("
) + r"""
int main(void)
{
    struct mtk_raw_pipeline pipe = { .hw_mode = 7 };
    struct v4l2_ctrl c = { .handler = &pipe, .elems = 1 };
    struct v4l2_mbus_framefmt fmt = { .width = 4000, .height = 3000, .code = 42 };
    struct mtk_cam_resource_sensor sensor = {
        .interval = { 1, 30 }, .pixel_rate = 548000000,
    };
    struct mtk_cam_resource a = { .sink_fmt = &fmt, .sensor_res = sensor, .status = 9 };
    struct mtk_raw_res_88 b = { .sink_fmt = &fmt, .sensor = sensor, .hw_mode = 0x1234567887654321 };
    struct mtk_raw_res_104 d = {
        .width = 4000, .height = 3000, .code = 42, .interval = { 1, 30 },
        .pixel_rate = 548000000, .hw_mode = 3, .pad = 0x12345678,
    };
    struct mtk_raw_res_88 out88;
    struct mtk_raw_res_104 out104;
    struct mtk_cam_resource out80;

    assert(V4L2_CID_MTK_CAM_RAW_RESOURCE_CALC == 0x9819e2);
    assert(mtk_raw_res_get(&c, &pipe) == -ENODATA);
    /* Invalid lengths must fail before even reading the payload. */
    for (unsigned i = 0; i <= 108; i++) {
        if (i == 80 || i == 88 || i == 104)
            continue;
        c.new_elems = i;
        assert(mtk_cam_raw_res_ctrl(&c, false) == -EINVAL);
        assert(mtk_cam_raw_res_ctrl(&c, true) == -EINVAL);
    }

    c.p_new.p = &a;
    c.new_elems = sizeof(a);
    assert(!mtk_cam_raw_res_ctrl(&c, false) && c.elems == 1);
    assert(!mtk_cam_raw_res_ctrl(&c, true) && c.elems == 80);
    assert(a.status == 9 && a.raw_res.pixel_mode == 2 && a.sink_fmt == &fmt);
    assert(pipe.hw_mode == 7);
    c.p_new.p = &out80;
    assert(!mtk_raw_res_get(&c, &pipe) && !out80.sink_fmt && out80.raw_res.pixel_mode == 2);

    memset(b.reserved, 0xa5, sizeof(b.reserved));
    c.p_new.p = &b;
    c.new_elems = sizeof(b);
    assert(!mtk_cam_raw_res_ctrl(&c, false) && c.elems == 80 && pipe.hw_mode == 7);
    assert(!mtk_cam_raw_res_ctrl(&c, true) && c.elems == 88);
    assert(b.sink_fmt == &fmt && b.hw_mode == 0x1234567887654321);
    assert(pipe.hw_mode == b.hw_mode && !pipe.user_res.status);
    assert(b.raw.pixel_mode == 2 && b.sensor.driver_buffered_pixel_rate == 440780213);
    for (unsigned i = 0; i < sizeof(b.reserved); i++)
        assert(b.reserved[i] == 0xa5);
    c.p_new.p = &out88;
    assert(!mtk_raw_res_get(&c, &pipe) && !out88.sink_fmt && out88.hw_mode == b.hw_mode);
    assert(!out88.reserved[0] && out88.raw.pixel_mode == 2);

    memset(d.reserved, 0x5a, sizeof(d.reserved));
    c.p_new.p = &d;
    c.new_elems = sizeof(d);
    assert(!mtk_cam_raw_res_ctrl(&c, false) && c.elems == 88);
    assert(!mtk_cam_raw_res_ctrl(&c, true) && c.elems == 104);
    assert(d.pad == 0x12345678 && d.raw.pixel_mode == 2 && pipe.hw_mode == 3);
    for (unsigned i = 0; i < sizeof(d.reserved); i++)
        assert(d.reserved[i] == 0x5a);
    c.p_new.p = &out104;
    assert(!mtk_raw_res_get(&c, &pipe));
    assert(out104.width == 4000 && out104.height == 3000 && out104.code == 42);
    assert(out104.hw_mode == 3 && out104.driver_buffered_pixel_rate == 440780213);

    c.p_new.p = &b;
    c.new_elems = sizeof(b);
    b.raw.strategy = 4;
    assert(mtk_cam_raw_res_ctrl(&c, true) == -EINVAL && c.elems == 104);
    b.raw.strategy = 0;
    b.sink_fmt = NULL;
    b.raw.raw_min = 0;
    assert(!mtk_cam_raw_res_ctrl(&c, false) && b.raw.raw_min == 1);
    assert(mtk_cam_raw_res_ctrl(&c, true) == -EINVAL && pipe.hw_mode == 3);
    pipe.subdev.entity = true;
    assert(!mtk_cam_raw_res_ctrl(&c, true) && c.elems == 88 && pipe.hw_mode == b.hw_mode);
    return 0;
}
"""

with tempfile.TemporaryDirectory() as tmp:
    binary = Path(tmp) / "resource"
    subprocess.run(
        ["cc", "-std=gnu11", "-Wall", "-Werror", "-fsanitize=address,undefined",
         "-fno-sanitize-recover=all", "-I", cam / "overlay/mtk-isp",
         "-I", cam.parents[1] / "include", "-x", "c", "-", "-o", binary],
        input=source, text=True, check=True,
    )
    subprocess.run([binary], check=True)
print("PASS: ISP7 RAW 80/88/104-byte TRY, SET, GET and invalid lengths")
