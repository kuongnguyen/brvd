#!/usr/bin/env python3
"""Generate anti-aliased LVGL 9.4 A8 monochrome automotive icons (stdlib-only, 8x8 supersampled SDF).
Outputs ui/graphite/assets/brvd_icons.h and ui/graphite/assets/brvd_icons.c."""
import math
import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_H = os.path.join(ROOT, "ui", "graphite", "assets", "brvd_icons.h")
OUT_C = os.path.join(ROOT, "ui", "graphite", "assets", "brvd_icons.c")


# --- 2D Signed Distance Primitives (normalized 0..1 coordinates) ---
def sd_circle(x, y, cx, cy, r):
    return math.hypot(x - cx, y - cy) - r


def sd_ring(x, y, cx, cy, r, t):
    return abs(math.hypot(x - cx, y - cy) - r) - t * 0.5


def sd_box(x, y, cx, cy, hw, hh, r=0.0):
    dx = abs(x - cx) - (hw - r)
    dy = abs(y - cy) - (hh - r)
    return math.hypot(max(dx, 0.0), max(dy, 0.0)) + min(max(dx, dy), 0.0) - r


def sd_seg(x, y, ax, ay, bx, by, r):
    px, py = x - ax, y - ay
    vx, vy = bx - ax, by - ay
    l2 = vx * vx + vy * vy
    h = max(0.0, min(1.0, (px * vx + py * vy) / l2)) if l2 > 0 else 0.0
    return math.hypot(px - vx * h, py - vy * h) - r


def sd_tri(x, y, ax, ay, bx, by, cx, cy):
    # Signed distance to triangle (CCW or CW)
    e0x, e0y = bx - ax, by - ay
    e1x, e1y = cx - bx, cy - by
    e2x, e2y = ax - cx, ay - cy
    v0x, v0y = x - ax, y - ay
    v1x, v1y = x - bx, y - by
    v2x, v2y = x - cx, y - cy

    def proj(vx, vy, ex, ey):
        t = max(0.0, min(1.0, (vx * ex + vy * ey) / (ex * ex + ey * ey)))
        return (vx - ex * t) ** 2 + (vy - ey * t) ** 2

    d = min(proj(v0x, v0y, e0x, e0y), proj(v1x, v1y, e1x, e1y), proj(v2x, v2y, e2x, e2y))
    area = e0x * (cy - ay) - e0y * (cx - ax)
    s = 1.0 if area >= 0 else -1.0
    c0 = s * (e0x * v0y - e0y * v0x)
    c1 = s * (e1x * v1y - e1y * v1x)
    c2 = s * (e2x * v2y - e2y * v2x)
    return (-1.0 if min(c0, c1, c2) >= 0 else 1.0) * math.sqrt(d)


def sd_arc(x, y, cx, cy, r, t, a0_deg, a1_deg):
    # Angle in degrees, 0 = right, 90 = down (screen coords), spanning [a0_deg, a1_deg]
    ang = math.degrees(math.atan2(y - cy, x - cx))
    # Wrap relative to a0
    rel = (ang - a0_deg) % 360.0
    span = (a1_deg - a0_deg) % 360.0
    if rel <= span:
        return abs(math.hypot(x - cx, y - cy) - r) - t * 0.5
    p0 = (cx + r * math.cos(math.radians(a0_deg)), cy + r * math.sin(math.radians(a0_deg)))
    p1 = (cx + r * math.cos(math.radians(a1_deg)), cy + r * math.sin(math.radians(a1_deg)))
    return min(math.hypot(x - p0[0], y - p0[1]), math.hypot(x - p1[0], y - p1[1])) - t * 0.5


def op_or(*vals):
    return min(vals)


def op_sub(a, b):
    return max(a, -b)


# --- Icon SDFs (in [0, 1] x [0, 1]) ---
def icon_speed(x, y):
    # Speedometer dial with needle & subtle ticks (matches mockup Drive / Vehicle Speed / Engine Load)
    dial = sd_arc(x, y, 0.50, 0.54, 0.38, 0.10, 145, 395)
    hub = sd_circle(x, y, 0.50, 0.56, 0.085)
    needle = sd_seg(x, y, 0.50, 0.56, 0.72, 0.34, 0.042)
    t1 = sd_seg(x, y, 0.25, 0.54, 0.30, 0.54, 0.024)
    t2 = sd_seg(x, y, 0.50, 0.28, 0.50, 0.33, 0.024)
    t3 = sd_seg(x, y, 0.32, 0.36, 0.36, 0.40, 0.024)
    return op_or(dial, hub, needle, t1, t2, t3)


def icon_speed_solid(x, y):
    # Filled speedometer badge for bottom nav (matches mockup Drive nav icon)
    body = sd_circle(x, y, 0.50, 0.52, 0.42)
    cut_bottom = sd_box(x, y, 0.50, 0.94, 0.50, 0.16)
    d = op_sub(body, cut_bottom)
    # Cut out needle & ticks inside the filled dial
    needle = sd_seg(x, y, 0.50, 0.58, 0.71, 0.35, 0.045)
    hub = sd_circle(x, y, 0.50, 0.58, 0.075)
    t1 = sd_circle(x, y, 0.26, 0.52, 0.04)
    t2 = sd_circle(x, y, 0.33, 0.34, 0.04)
    t3 = sd_circle(x, y, 0.50, 0.26, 0.04)
    t4 = sd_circle(x, y, 0.74, 0.52, 0.04)
    return op_sub(d, op_or(needle, hub, t1, t2, t3, t4))


def icon_coolant(x, y):
    # Thermometer over two water waves (exact match to mockup COOLANT icon)
    stem = sd_seg(x, y, 0.50, 0.14, 0.50, 0.54, 0.068)
    bulb = sd_circle(x, y, 0.50, 0.58, 0.12)
    tick1 = sd_seg(x, y, 0.61, 0.23, 0.72, 0.23, 0.032)
    tick2 = sd_seg(x, y, 0.61, 0.35, 0.72, 0.35, 0.032)
    # Two horizontal wave lines underneath
    w1 = abs(y - (0.76 + 0.032 * math.sin((x - 0.14) * math.pi * 4.5))) - 0.036
    w1 = max(w1, abs(x - 0.50) - 0.38)
    w2 = abs(y - (0.89 + 0.032 * math.sin((x - 0.14) * math.pi * 4.5))) - 0.036
    w2 = max(w2, abs(x - 0.50) - 0.32)
    return op_or(stem, bulb, tick1, tick2, w1, w2)


def icon_voltage(x, y):
    # Crisp lightning bolt (exact match to mockup ECU VOLTAGE icon)
    top = sd_tri(x, y, 0.58, 0.08, 0.22, 0.54, 0.52, 0.54)
    bot = sd_tri(x, y, 0.42, 0.92, 0.78, 0.46, 0.48, 0.46)
    return op_or(top, bot)


def icon_route(x, y):
    # Winding S-route with start dot & destination pin (matches mockup TRIP & Journeys)
    # Top-right pin
    pin_head = sd_circle(x, y, 0.68, 0.26, 0.16)
    pin_tip = sd_tri(x, y, 0.55, 0.33, 0.81, 0.33, 0.68, 0.53)
    pin = op_sub(op_or(pin_head, pin_tip), sd_circle(x, y, 0.68, 0.26, 0.06))
    # Winding path from bottom-left to pin base
    s1 = sd_seg(x, y, 0.24, 0.80, 0.52, 0.80, 0.052)
    s2 = sd_arc(x, y, 0.52, 0.68, 0.12, 0.104, -90, 90)
    s3 = sd_seg(x, y, 0.36, 0.56, 0.52, 0.56, 0.052)
    s4 = sd_arc(x, y, 0.36, 0.46, 0.10, 0.104, 90, 270)
    dot = sd_circle(x, y, 0.24, 0.80, 0.095)
    return op_or(pin, s1, s2, s3, s4, dot)


def icon_clock(x, y):
    # Clock circle with hands (matches mockup DRIVE TIME)
    outer = sd_ring(x, y, 0.50, 0.50, 0.38, 0.105)
    h1 = sd_seg(x, y, 0.50, 0.50, 0.50, 0.28, 0.05)
    h2 = sd_seg(x, y, 0.50, 0.50, 0.67, 0.57, 0.05)
    return op_or(outer, h1, h2)


def icon_fuel(x, y):
    # Fuel pump dispenser with hose & nozzle (matches mockup FUEL (EST.))
    body = sd_box(x, y, 0.38, 0.54, 0.22, 0.34, 0.06)
    win = sd_box(x, y, 0.38, 0.35, 0.13, 0.09, 0.025)
    base = sd_box(x, y, 0.38, 0.88, 0.27, 0.045, 0.02)
    pump = op_or(op_sub(body, win), base)
    # Hose on right side
    h1 = sd_seg(x, y, 0.60, 0.44, 0.72, 0.44, 0.042)
    h2 = sd_seg(x, y, 0.72, 0.44, 0.72, 0.74, 0.042)
    h3 = sd_arc(x, y, 0.79, 0.74, 0.07, 0.084, 0, 180)
    h4 = sd_seg(x, y, 0.86, 0.74, 0.86, 0.32, 0.042)
    noz = sd_seg(x, y, 0.86, 0.32, 0.76, 0.20, 0.048)
    return op_or(pump, h1, h2, h3, h4, noz)


def icon_car(x, y):
    # Front car silhouette (matches mockup My Vehicle)
    roof = sd_box(x, y, 0.50, 0.36, 0.28, 0.14, 0.08)
    body = sd_box(x, y, 0.50, 0.60, 0.39, 0.15, 0.07)
    w_l = sd_box(x, y, 0.22, 0.78, 0.08, 0.10, 0.04)
    w_r = sd_box(x, y, 0.78, 0.78, 0.08, 0.10, 0.04)
    car = op_or(roof, body, w_l, w_r)
    wind = sd_box(x, y, 0.50, 0.36, 0.21, 0.08, 0.03)
    hl_l = sd_circle(x, y, 0.26, 0.60, 0.065)
    hl_r = sd_circle(x, y, 0.74, 0.60, 0.065)
    return op_sub(car, op_or(wind, hl_l, hl_r))


def icon_heart(x, y):
    # Heart with ECG pulse cutout (matches mockup Health)
    c1 = sd_circle(x, y, 0.33, 0.35, 0.21)
    c2 = sd_circle(x, y, 0.67, 0.35, 0.21)
    tri = sd_tri(x, y, 0.135, 0.42, 0.865, 0.42, 0.50, 0.88)
    heart = op_or(c1, c2, tri)
    # Pulse line carved across center
    p1 = sd_seg(x, y, 0.14, 0.52, 0.34, 0.52, 0.038)
    p2 = sd_seg(x, y, 0.34, 0.52, 0.43, 0.36, 0.038)
    p3 = sd_seg(x, y, 0.43, 0.36, 0.55, 0.66, 0.038)
    p4 = sd_seg(x, y, 0.55, 0.66, 0.64, 0.52, 0.038)
    p5 = sd_seg(x, y, 0.64, 0.52, 0.86, 0.52, 0.038)
    return op_sub(heart, op_or(p1, p2, p3, p4, p5))


def icon_sliders(x, y):
    # 3 horizontal sliders with knobs (matches mockup Settings)
    l1 = sd_seg(x, y, 0.14, 0.24, 0.86, 0.24, 0.042)
    l2 = sd_seg(x, y, 0.14, 0.50, 0.86, 0.50, 0.042)
    l3 = sd_seg(x, y, 0.14, 0.76, 0.86, 0.76, 0.042)
    k1 = sd_circle(x, y, 0.34, 0.24, 0.105)
    k2 = sd_circle(x, y, 0.68, 0.50, 0.105)
    k3 = sd_circle(x, y, 0.44, 0.76, 0.105)
    return op_or(l1, l2, l3, k1, k2, k3)


def icon_alert(x, y):
    # Rounded warning triangle with '!' cutout (for DTCs / MIL distance)
    tri = sd_tri(x, y, 0.50, 0.12, 0.10, 0.86, 0.90, 0.86) - 0.04
    stem = sd_seg(x, y, 0.50, 0.35, 0.50, 0.58, 0.052)
    dot = sd_circle(x, y, 0.50, 0.73, 0.056)
    return op_sub(tri, op_or(stem, dot))


def icon_ble(x, y):
    # Bluetooth rune (for Settings Connectivity)
    spine = sd_seg(x, y, 0.48, 0.12, 0.48, 0.88, 0.048)
    t1 = sd_seg(x, y, 0.48, 0.12, 0.74, 0.33, 0.048)
    t2 = sd_seg(x, y, 0.74, 0.33, 0.26, 0.67, 0.048)
    b1 = sd_seg(x, y, 0.26, 0.33, 0.74, 0.67, 0.048)
    b2 = sd_seg(x, y, 0.74, 0.67, 0.48, 0.88, 0.048)
    return op_or(spine, t1, t2, b1, b2)


def rasterize(fn, size, ss=8):
    buf = bytearray(size * size)
    inv = 1.0 / (size * ss)
    scale = 1.0 / (ss * ss)
    for py in range(size):
        for px in range(size):
            acc = 0.0
            for sy in range(ss):
                y = (py * ss + sy + 0.5) * inv
                for sx in range(ss):
                    x = (px * ss + sx + 0.5) * inv
                    if fn(x, y) <= 0.0:
                        acc += 1.0
            buf[py * size + px] = int(round(acc * scale * 255.0))
    return bytes(buf)


ICONS = [
    # 20x20 bottom nav icons
    ("brvd_nav_drive", 20, icon_speed_solid),
    ("brvd_nav_vehicle", 20, icon_car),
    ("brvd_nav_journeys", 20, icon_route),
    ("brvd_nav_health", 20, icon_heart),
    ("brvd_nav_settings", 20, icon_sliders),
    # 16x16 card headline icons
    ("brvd_ic_speed", 16, icon_speed),
    ("brvd_ic_coolant", 16, icon_coolant),
    ("brvd_ic_voltage", 16, icon_voltage),
    ("brvd_ic_route", 16, icon_route),
    ("brvd_ic_clock", 16, icon_clock),
    ("brvd_ic_fuel", 16, icon_fuel),
    ("brvd_ic_car", 16, icon_car),
    ("brvd_ic_heart", 16, icon_heart),
    ("brvd_ic_sliders", 16, icon_sliders),
    ("brvd_ic_alert", 16, icon_alert),
    ("brvd_ic_ble", 16, icon_ble),
]


def main():
    h_lines = [
        "/* Generated by tools/ux5-gen-icons.py (LVGL 9.4 A8 monochrome icons). Do not edit. */",
        "#pragma once",
        "#include <lvgl.h>",
        "#ifdef __cplusplus",
        'extern "C" {',
        "#endif",
    ]
    c_lines = [
        "/* Generated by tools/ux5-gen-icons.py (LVGL 9.4 A8 monochrome icons). Do not edit. */",
        '#include "brvd_icons.h"',
        "",
    ]
    total_bytes = 0
    for name, size, fn in ICONS:
        data = rasterize(fn, size)
        total_bytes += len(data)
        h_lines.append(f"extern const lv_image_dsc_t {name};")
        c_lines.append(f"static const uint8_t {name}_map[{len(data)}] = {{")
        for i in range(0, len(data), 16):
            row = ", ".join(f"0x{b:02x}" for b in data[i:i + 16])
            c_lines.append(f"  {row},")
        c_lines.append("};")
        c_lines.append(f"const lv_image_dsc_t {name} = {{")
        c_lines.append(
            f"  .header = {{ .magic = LV_IMAGE_HEADER_MAGIC, .cf = LV_COLOR_FORMAT_A8, .flags = 0,"
        )
        c_lines.append(f"              .w = {size}, .h = {size}, .stride = {size}, .reserved_2 = 0 }},")
        c_lines.append(f"  .data_size = {len(data)},")
        c_lines.append(f"  .data = {name}_map,")
        c_lines.append("};")
        c_lines.append("")

    h_lines += ["#ifdef __cplusplus", "}", "#endif", ""]
    with open(OUT_H, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(h_lines))
    with open(OUT_C, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(c_lines))
    print(f"Generated {len(ICONS)} icons ({total_bytes} bytes total) -> {OUT_H}, {OUT_C}")


if __name__ == "__main__":
    main()
