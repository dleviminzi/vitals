import math
import os
import struct
import zlib


def dist_seg(px, py, ax, ay, bx, by):
    vx, vy = bx - ax, by - ay
    wx, wy = px - ax, py - ay
    c1 = vx * wx + vy * wy
    if c1 <= 0.0:
        return math.hypot(px - ax, py - ay)
    c2 = vx * vx + vy * vy
    if c2 <= c1:
        return math.hypot(px - bx, py - by)
    t = c1 / c2
    return math.hypot(px - (ax + t * vx), py - (ay + t * vy))


def sd_rounded_box(px, py, bx, by, r):
    qx = abs(px) - bx + r
    qy = abs(py) - by + r
    return math.hypot(max(qx, 0.0), max(qy, 0.0)) + min(max(qx, qy), 0.0) - r


# Normalized pulse polyline in [-1, 1] space
PULSE_PTS = [
    (-0.74, 0.06),
    (-0.42, 0.06),
    (-0.28, 0.24),
    (-0.08, -0.48),
    (0.14, 0.44),
    (0.32, -0.10),
    (0.46, 0.06),
    (0.72, 0.06),
]


def sample_color(nx, ny, size):
    # Rounded square tile in [-1, 1]
    sd = sd_rounded_box(nx, ny, 0.90, 0.90, 0.28)
    aa = 2.2 / size
    if sd > aa:
        return (0.0, 0.0, 0.0, 0.0)

    tile_alpha = max(0.0, min(1.0, (aa - sd) / (2.0 * aa)))

    # Base graphite surface with subtle top-to-bottom depth
    grad = (ny + 1.0) * 0.5
    r = 24.0 - grad * 7.0
    g = 24.0 - grad * 7.0
    b = 29.0 - grad * 8.0

    # Subtle outer rim
    rim_w = max(0.045, 2.2 / size)
    if sd > -rim_w:
        rim_t = max(0.0, min(1.0, (sd + rim_w) / rim_w))
        r = r + (54.0 - r) * rim_t * 0.85
        g = g + (54.0 - g) * rim_t * 0.85
        b = b + (64.0 - b) * rim_t * 0.85

    # Distance to ECG pulse polyline
    d_pulse = 99.0
    for i in range(len(PULSE_PTS) - 1):
        ax, ay = PULSE_PTS[i]
        bx, by = PULSE_PTS[i + 1]
        d = dist_seg(nx, ny, ax, ay, bx, by)
        if d < d_pulse:
            d_pulse = d

    # Soft orange ambient glow around pulse
    glow = math.exp(- (d_pulse * d_pulse) / 0.032) * 0.26
    r = r * (1.0 - glow) + 249.0 * glow
    g = g * (1.0 - glow) + 115.0 * glow
    b = b * (1.0 - glow) + 22.0 * glow

    # Crisp orange waveform stroke (scales slightly thicker at 16/24px for legibility)
    stroke_r = 0.072 if size >= 48 else (0.095 if size >= 24 else 0.115)
    if d_pulse < stroke_r + aa:
        st = max(0.0, min(1.0, (stroke_r + aa - d_pulse) / (2.0 * aa)))
        r = r * (1.0 - st) + 249.0 * st
        g = g * (1.0 - st) + 115.0 * st
        b = b * (1.0 - st) + 22.0 * st

    # Bright warm highlight dot on right tip
    ex, ey = PULSE_PTS[-1]
    d_dot = math.hypot(nx - ex, ny - ey)
    dot_r = stroke_r * 1.45
    if d_dot < dot_r + aa:
        dt = max(0.0, min(1.0, (dot_r + aa - d_dot) / (2.0 * aa)))
        r = r * (1.0 - dt) + 253.0 * dt
        g = g * (1.0 - dt) + 186.0 * dt
        b = b * (1.0 - dt) + 116.0 * dt

    return (r, g, b, tile_alpha)


def render_png(size):
    ss = 3 if size <= 64 else 2
    rows = bytearray()
    for y in range(size):
        rows.append(0)  # PNG filter type 0
        for x in range(size):
            ar = ag = ab = aa = 0.0
            for sy in range(ss):
                for sx in range(ss):
                    px = (x + (sx + 0.5) / ss) / size * 2.0 - 1.0
                    py = (y + (sy + 0.5) / ss) / size * 2.0 - 1.0
                    r, g, b, a = sample_color(px, py, size)
                    ar += r * a
                    ag += g * a
                    ab += b * a
                    aa += a
            n = float(ss * ss)
            aa /= n
            if aa > 1e-4:
                r = min(255, max(0, int(round(ar / n / aa))))
                g = min(255, max(0, int(round(ag / n / aa))))
                b = min(255, max(0, int(round(ab / n / aa))))
                a = min(255, max(0, int(round(aa * 255.0))))
            else:
                r = g = b = a = 0
            rows.extend((r, g, b, a))

    def chunk(tag, data):
        crc = zlib.crc32(tag + data) & 0xFFFFFFFF
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", crc)

    ihdr = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    idat = zlib.compress(bytes(rows), 9)
    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", ihdr) + chunk(b"IDAT", idat) + chunk(b"IEND", b"")


def write_ico(path, sizes):
    images = [(s, render_png(s)) for s in sizes]
    out = bytearray(struct.pack("<HHH", 0, 1, len(images)))
    offset = 6 + 16 * len(images)
    for s, data in images:
        dim = 0 if s >= 256 else s
        out.extend(struct.pack("<BBBBHHII", dim, dim, 0, 0, 1, 32, len(data), offset))
        offset += len(data)
    for _, data in images:
        out.extend(data)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "wb") as f:
        f.write(out)
    return images[-1][1]


if __name__ == "__main__":
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    ico_path = os.path.join(root, "assets", "vitals.ico")
    png_path = os.path.join(root, "assets", "vitals.png")
    png256 = write_ico(ico_path, [16, 24, 32, 48, 64, 128, 256])
    with open(png_path, "wb") as f:
        f.write(png256)
    print(f"Wrote {ico_path} and {png_path}")
