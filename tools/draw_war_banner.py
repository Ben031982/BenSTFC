"""Draws the NGO War Edition's galaxy banner (a target reticle with two crossed swords) and its edge arrow as PNGs.

Pure Python: shapes are tested per sample, 4x4 samples per pixel, written with zlib. Usage:
  python draw_banner.py <out_dir>
"""
import math
import struct
import sys
import zlib


def hexc(h, a=1.0):
    h = h.lstrip('#')
    return (int(h[0:2], 16) / 255, int(h[2:4], 16) / 255, int(h[4:6], 16) / 255, a)


def seg_dist(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay
    l2 = dx * dx + dy * dy
    t = 0 if l2 == 0 else max(0, min(1, ((px - ax) * dx + (py - ay) * dy) / l2))
    qx, qy = ax + t * dx - px, ay + t * dy - py
    return math.sqrt(qx * qx + qy * qy)


def in_poly(px, py, pts):
    inside = False
    n = len(pts)
    j = n - 1
    for i in range(n):
        xi, yi = pts[i]
        xj, yj = pts[j]
        if (yi > py) != (yj > py) and px < (xj - xi) * (py - yi) / (yj - yi) + xi:
            inside = not inside
        j = i
    return inside


class Poly:
    def __init__(self, pts, color, grow=0.0):
        self.pts, self.color, self.grow = pts, color, grow
        xs = [p[0] for p in pts]
        ys = [p[1] for p in pts]
        self.box = (min(xs) - grow, min(ys) - grow, max(xs) + grow, max(ys) + grow)

    def hit(self, x, y):
        b = self.box
        if x < b[0] or x > b[2] or y < b[1] or y > b[3]:
            return False
        if in_poly(x, y, self.pts):
            return True
        if self.grow <= 0:
            return False
        n = len(self.pts)
        return any(seg_dist(x, y, *self.pts[i], *self.pts[(i + 1) % n]) <= self.grow for i in range(n))


class Circle:
    def __init__(self, cx, cy, r, color, inner=0.0):
        self.cx, self.cy, self.r, self.inner, self.color = cx, cy, r, inner, color

    def hit(self, x, y):
        d = math.hypot(x - self.cx, y - self.cy)
        return self.inner <= d <= self.r


class Turned:
    """A shape turned by `deg` degrees and moved by (dx, dy) after a move by (tx, ty) in its own space."""

    def __init__(self, shape, deg, tx=0.0, ty=0.0):
        self.shape, self.color = shape, shape.color
        self.c, self.s = math.cos(math.radians(deg)), math.sin(math.radians(deg))
        self.tx, self.ty = tx, ty

    def hit(self, x, y):
        # Inverse: turn back, then undo the move.
        lx = self.c * x + self.s * y - self.tx
        ly = -self.s * x + self.c * y - self.ty
        return self.shape.hit(lx, ly)


def rect(x0, y0, x1, y1, color, grow=0.0):
    return Poly([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], color, grow)


BLACK = hexc('000000')
RED = hexc('ff3b30')
DARK_RED = hexc('8b0d0d')
STEEL = hexc('e9edf2')
FULLER = hexc('9aa4b0')
GOLD = hexc('ffb300')
GRIP = hexc('3a1a0e')
WRAP = hexc('7a3a1e')
BACK = hexc('0b0b0f', 0.88)


def sword():
    """A sword pointing up, its guard at y=22, in its own units."""
    blade = [(0, -122), (7.5, -107), (7.5, 22), (-7.5, 22), (-7.5, -107)]
    guard = [(-26, 22), (26, 22), (28, 30), (-28, 30)]
    shapes = [
        Poly(blade, BLACK, 2.2),
        Poly(guard, BLACK, 2.2),
        Circle(-28, 26, 6, BLACK), Circle(28, 26, 6, BLACK),
        rect(-4.5, 30, 4.5, 54, BLACK, 1.8),
        Circle(0, 60, 9, BLACK),
        Poly(blade, STEEL),
        rect(-1.2, -106, 1.2, 16, FULLER),
        Poly(guard, GOLD),
        Circle(-28, 26, 4, GOLD), Circle(28, 26, 4, GOLD),
        rect(-4.5, 30, 4.5, 54, GRIP),
    ]
    for y in (34, 40, 46):
        shapes.append(Poly([(-4.5, y), (4.5, y + 3), (4.5, y + 4.6), (-4.5, y + 1.6)], WRAP))
    shapes.append(Circle(0, 60, 7, GOLD))
    return shapes


def target():
    shapes = [Circle(0, 0, 58, BACK), Circle(0, 0, 59.5, RED, 55.5), Circle(0, 0, 47, DARK_RED, 39)]
    for a in (0, 90, 180, 270):
        shapes.append(Turned(rect(-3.2, -76, 3.2, -48, BLACK, 1.5), a))
        shapes.append(Turned(rect(-3.2, -76, 3.2, -48, RED), a))
    for a in (45, 135, 225, 270 + 45):
        shapes.append(Turned(rect(-1.6, -46, 1.6, -35, RED), a))
    for deg in (-36, 36):
        shapes += [Turned(s, deg, 0, 30) for s in sword()]
    shapes += [Circle(0, 0, 7, BLACK), Circle(0, 0, 5, RED)]
    return shapes


def arrow():
    tri = [(-22, -30), (34, 0), (-22, 30), (-10, 0)]
    return [Poly(tri, BLACK, 3), Poly(tri, RED)]


def render(shapes, size, half, path, samples=4):
    scale = 2 * half / size
    rows = []
    for py in range(size):
        row = bytearray([0])
        for px in range(size):
            r = g = b = a = 0.0
            for sy in range(samples):
                for sx in range(samples):
                    x = -half + (px + (sx + 0.5) / samples) * scale
                    y = -half + (py + (sy + 0.5) / samples) * scale
                    cr = cg = cb = ca = 0.0
                    for shape in shapes:
                        if shape.hit(x, y):
                            sr, sg, sb, sa = shape.color
                            cr = sr * sa + cr * (1 - sa)
                            cg = sg * sa + cg * (1 - sa)
                            cb = sb * sa + cb * (1 - sa)
                            ca = sa + ca * (1 - sa)
                    r += cr
                    g += cg
                    b += cb
                    a += ca
            n = samples * samples
            a /= n
            if a > 0:
                r, g, b = r / n / a, g / n / a, b / n / a
            row += bytes([round(min(1, r) * 255), round(min(1, g) * 255), round(min(1, b) * 255), round(a * 255)])
        rows.append(bytes(row))

    def chunk(kind, data):
        return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data) & 0xFFFFFFFF)

    png = b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', size, size, 8, 6, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(b''.join(rows), 9)) + chunk(b'IEND', b'')
    with open(path, 'wb') as file:
        file.write(png)


if __name__ == '__main__':
    out = sys.argv[1]
    render(target(), 256, 108, out + '/war_banner_target.png')
    render(arrow(), 64, 40, out + '/war_banner_arrow.png')
