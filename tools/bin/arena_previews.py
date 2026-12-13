"""Render a top-down preview PNG of every arena in arenas.ini.

    python tools/bin/arena_previews.py [arenas.ini] [out_dir]

Runs `gtadump map` (lids, 64 px a block) over each arena's rect plus a
2-block margin through WSL, scales it down to 16 px a block, darkens the
margin outside the rect, and marks starts (green circle, line = facing,
number) and crates (square, label: 1 pistol 2 MG 3 rocket 4 flame A armour
H health). Needs the host tools built (tools/bin/build_host.sh) and PIL.
"""
import os
import subprocess
import sys

from PIL import Image, ImageDraw

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
INI = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, "arenas.ini")
OUT = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, "previews")
WSL_ROOT = "/mnt/c/temp/amiga_gta_mp/B"
DATA = "/mnt/c/temp/amiga_gta/work/GTADATA"
CITY = {1: ("nyc.cmp", "style001.gry"), 2: ("sanb.cmp", "style002.gry"),
        3: ("miami.cmp", "style003.gry")}
PX = 16          # output pixels per block
MARGIN = 2       # blocks of context outside the rect


def parse(path):
    arenas, cur = [], None
    for line in open(path):
        line = line.split(";", 1)[0].strip()
        if not line:
            continue
        if line.startswith("["):
            cur = {"name": line[1:line.index("]")], "start": [], "crate": []}
            arenas.append(cur)
            continue
        k, *v = line.split()
        if k in ("city", "cars", "peds"):
            cur[k] = int(v[0])
        elif k == "rect":
            cur["rect"] = [int(x) for x in v]
        elif k == "start":
            cur["start"].append([int(x) for x in v])
        elif k == "crate":
            cur["crate"].append((int(v[0]), int(v[1]), v[2], int(v[3])))
    return arenas


def sin_cos(a):
    import math
    r = a * 2 * math.pi / 256
    return math.sin(r), -math.cos(r)   # 0 N (up), 64 E


def render(a):
    x0, y0, x1, y1 = a["rect"]
    mx, my = max(0, x0 - MARGIN), max(0, y0 - MARGIN)
    w = min(256, x1 + MARGIN) - mx
    h = min(256, y1 + MARGIN) - my
    cmp_, gry = CITY[a["city"]]
    bmp = "/tmp/arena_%s.bmp" % a["name"]
    cmd = ("cd %s && build/host/gtadump map %s/%s %s/%s %d %d %d %d %s >/dev/null"
           % (WSL_ROOT, DATA, cmp_, DATA, gry, mx, my, w, h, bmp))
    subprocess.run(["wsl", "-e", "sh", "-c", cmd], check=True, timeout=180)
    local = os.path.join(OUT, "_tmp.bmp")
    subprocess.run(["wsl", "-e", "sh", "-c",
                    "cp %s %s/previews/_tmp.bmp" % (bmp, WSL_ROOT)], check=True, timeout=180)
    im = Image.open(local).convert("RGB")
    os.remove(local)
    im = im.resize((w * PX, h * PX), Image.LANCZOS)

    # darken outside the rect
    shade = Image.new("RGB", im.size, (0, 0, 0))
    mask = Image.new("L", im.size, 150)
    ImageDraw.Draw(mask).rectangle(
        [(x0 - mx) * PX, (y0 - my) * PX, (x1 - mx) * PX - 1, (y1 - my) * PX - 1], fill=0)
    im = Image.composite(shade, im, mask)
    d = ImageDraw.Draw(im)
    d.rectangle([(x0 - mx) * PX, (y0 - my) * PX, (x1 - mx) * PX - 1, (y1 - my) * PX - 1],
                outline=(255, 255, 0), width=2)

    for i, (bx, by, f) in enumerate(a["start"]):
        cx, cy = (bx - mx) * PX + PX // 2, (by - my) * PX + PX // 2
        s, c = sin_cos(f)
        d.ellipse([cx - 7, cy - 7, cx + 7, cy + 7], fill=(0, 200, 0), outline=(255, 255, 255))
        d.line([cx, cy, cx + s * 16, cy + c * 16], fill=(255, 255, 255), width=3)
        d.text((cx - 3, cy - 6), str(i), fill=(0, 0, 0))
    col = {"1": (255, 140, 0), "2": (255, 60, 60), "3": (200, 0, 200), "4": (255, 220, 0),
           "armour": (60, 140, 255), "health": (255, 255, 255)}
    lab = {"armour": "A", "health": "H"}
    for bx, by, what, _ in a["crate"]:
        cx, cy = (bx - mx) * PX + PX // 2, (by - my) * PX + PX // 2
        d.rectangle([cx - 7, cy - 7, cx + 7, cy + 7], fill=col.get(what, (128, 128, 128)),
                    outline=(0, 0, 0), width=2)
        d.text((cx - 3, cy - 6), lab.get(what, what), fill=(0, 0, 0))
    d.text((4, 4), "%s  city %d  rect %d %d %d %d" % (a["name"], a["city"], x0, y0, x1, y1),
           fill=(255, 255, 0))
    out = os.path.join(OUT, a["name"] + ".png")
    im.save(out)
    print("wrote", out, im.size)


def main():
    os.makedirs(OUT, exist_ok=True)
    for a in parse(INI):
        render(a)


if __name__ == "__main__":
    main()
