#!/usr/bin/env python3
"""Draw the flat "scene" wallpapers in the style of the lighthouse in docs/tilesnx-mockup.html.

Writes assets/scenes/*.svg (the source art, 1440x810). tools/render_scenes.py turns
them into romfs/wallpapers/scene-*.png. The first scene is the mockup's own drawing.
x 0..160 is only seen while Start is scrolled; y 0..45 and 765..810 are cropped off.
"""
import math
import random
from pathlib import Path

OUT = Path(__file__).resolve().parent.parent / "assets" / "scenes"


def sky(*stops):
    s = "".join(f'<stop offset="{o}" stop-color="{c}"/>' for o, c in stops)
    return (f'<defs><linearGradient id="sky" x1="0" y1="0" x2="0" y2="1">{s}</linearGradient></defs>'
            '<rect width="1440" height="810" fill="url(#sky)"/>')


def path(d, fill, op=1):
    return f'<path d="{d}" fill="{fill}" opacity="{op}"/>'


def circle(x, y, r, fill, op=1):
    return f'<circle cx="{x:.1f}" cy="{y:.1f}" r="{r}" fill="{fill}" opacity="{op}"/>'


def rect(x, y, w, h, fill, op=1):
    return f'<rect x="{x}" y="{y}" width="{w}" height="{h}" fill="{fill}" opacity="{op}"/>'


def poly(pts, fill, op=1):
    return path("M" + "L".join(f"{x:.0f} {y:.0f}" for x, y in pts) + "z", fill, op)


def land(pts, fill, op=1):
    return poly([(0, 810)] + pts + [(1440, 810)], fill, op)


def hills(base, amp, wave, phase, fill):
    return land([(x, base + amp * math.sin(x / wave + phase) + amp * .4 * math.sin(x / wave * 2.3 + phase * 2))
                 for x in range(0, 1441, 12)], fill)


def stars(seed, n, bottom):
    r = random.Random(seed)
    return "".join(circle(r.uniform(0, 1440), r.uniform(50, bottom), r.choice([1.5, 1.5, 2]), "#fff", .85) for _ in range(n))


def lighthouse_shape(tower="#d9e4e6", shade="#8fa9b3", red="#a3283b", dark="#061722", lamp="#fff3b8"):
    # The shapes of the mockup, unchanged.
    return (path("M740 720c40-120 110-172 270-180 120 0 200 40 270 90l400 80v120H740z", dark)
            + path("M968 556l18-270h60l18 270z", tower) + path("M1022 286h24l18 270h-42z", shade)
            + path("M982 350h68l4 60h-76zM974 470h84l4 60h-92z", red)
            + path("M976 286h80v-12h-80zM990 274h52v-58h-52z", dark)
            + rect(1001, 224, 30, 42, lamp) + path("M982 216l34-34 34 34z", red))


def lighthouse():
    dots = [(120, 90, 2), (260, 180, 1.5), (390, 60, 2), (520, 150, 1.5), (640, 70, 2), (760, 190, 1.5), (850, 50, 2),
            (1130, 80, 2), (1210, 200, 1.5), (70, 270, 1.5), (1300, 110, 2), (-40, 130, 1.5)]
    return (sky((0, "#0d2338"), (1, "#2c6a7f")) + '<g transform="translate(80 45)">'
            + "".join(circle(x, y, r, "#fff") for x, y, r in dots)
            + path("M1010 222L-90 44v227l1100-15z", "#fff3b8", .2)
            + path("M-90 460l90-20 120-60 130 50 150-90 190 100 130-46 170 66 120-40 270 80 200-50v130H-90z", "#1d4c62")
            + rect(-90, 480, 1460, 300, "#0b2c40") + lighthouse_shape() + "</g>")


def lighthouse_sunset():
    return (sky((0, "#3b1c4a"), (.45, "#a13d56"), (.68, "#d9774a")) + circle(420, 505, 78, "#f7c873")
            + land([(0, 480), (160, 440), (330, 500), (520, 455), (760, 515), (1000, 480), (1440, 520)], "#7a3352")
            + rect(0, 525, 1440, 285, "#43203f")
            + "".join(rect(420 - w / 2, y, w, 6, "#f7c873", .45) for y, w in ((540, 150), (562, 110), (586, 130), (612, 70), (640, 90)))
            + '<g transform="translate(80 45)">' + lighthouse_shape("#f0ddd0", "#bf9a98", "#8c2438", "#1d0d20") + "</g>")


def peaks():
    s = sky((0, "#10183a"), (1, "#4a5f94")) + stars(3, 34, 300) + path("M1140 128a62 62 0 1 0 40 78a50 50 0 0 1-40-78z", "#f1ecd2")
    s += land([(0, 470), (170, 330), (300, 430), (480, 270), (660, 450), (820, 340), (1010, 470), (1210, 320), (1440, 460)], "#35477b")
    for x, y, w in ((300, 300, 330), (760, 250, 400), (1230, 330, 320)):
        s += poly([(x - w, 810), (x, y), (x + w, 810)], "#24335f") + poly([(x, y), (x + w, 810), (x + w * .15, 810)], "#1b2750")
        k = w / 510
        s += poly([(x - 100 * k * w / w, y + 100 * k * 510 / w), (x, y), (x + 100 * k, y + 100 * k * 510 / w),
                   (x + 45 * k, y + 78 * k), (x, y + 125 * k), (x - 45 * k, y + 80 * k)], "#dfe6f2")
    return s + hills(660, 22, 190, 1, "#101a3a")


def dunes():
    s = sky((0, "#6b2d4f"), (.7, "#e08a50")) + circle(1000, 260, 82, "#fbd88f")
    s += hills(470, 34, 230, .4, "#b35a45") + hills(545, 40, 270, 2.2, "#8f4040") + hills(630, 36, 240, 4, "#6a2d3b")
    s += poly([(0, 810), (0, 690), (380, 600), (820, 720), (1020, 810)], "#481f31")
    s += poly([(380, 600), (820, 720), (1020, 810), (500, 810)], "#37172a")
    return s


def pine(x, y, h, fill):
    w = h * .42
    return "".join(poly([(x - w * k, y - h * b), (x, y - h * t), (x + w * k, y - h * b)], fill)
                   for k, b, t in ((.5, 0, .5), (.4, .27, .74), (.28, .52, 1)))


def forest():
    s = sky((0, "#0f3a40"), (1, "#7fae9b")) + circle(980, 230, 70, "#e6efc9", .75)
    for seed, base, h, col, step in ((1, 520, 170, "#5d9486", 62), (2, 610, 230, "#357064", 84), (3, 720, 300, "#1b4a45", 112), (4, 830, 330, "#0b2a2b", 150)):
        r = random.Random(seed)
        s += rect(0, base - 6, 1440, 810 - base + 6, col)
        x = -40
        while x < 1500:
            s += pine(x, base, h * r.uniform(.65, 1.1), col)
            x += step * r.uniform(.6, 1.2)
    return s


def lit_windows(r, x, w, top, lit):
    # Every place draws one number, lit or not, so the picture never changes.
    return "".join(rect(wx, wy, 9, 13, "#f7cf7e", .8) for wy in range(top, 790, 26) for wx in range(x + 12, x + w - 14, 20)
                   if r.random() < lit)


def city():
    s = sky((0, "#141233"), (.8, "#6b3f78")) + stars(8, 26, 280) + circle(300, 210, 56, "#f3e3c3")
    for seed, base, lo, hi, col, lit in ((5, 810, 330, 500, "#3c2c5e", 0), (6, 810, 230, 420, "#241c45", .28), (7, 810, 110, 260, "#110e29", .2)):
        r = random.Random(seed)
        x = -10
        while x < 1440:
            w, h = r.randrange(60, 125), r.randrange(lo, hi)
            s += rect(x, base - h, w, h, col)
            if r.random() < .3:
                s += rect(x + w // 2 - 2, base - h - 40, 4, 40, col)
            if lit:
                s += lit_windows(r, x, w, base - h + 18, lit)
            x += w + r.randrange(0, 14)
    return s


def sailboat():
    s = sky((0, "#0b3954"), (.62, "#e2946b")) + circle(560, 470, 92, "#fbdc9a")
    s += land([(0, 455), (120, 420), (260, 470), (400, 500), (1040, 500), (1180, 440), (1300, 470), (1440, 410)], "#7b5a68") + rect(0, 495, 1440, 315, "#124a63")
    r = random.Random(4)
    for y in range(508, 700, 20):
        w = r.randrange(70, 210)
        s += rect(560 - w / 2 + r.randrange(-24, 24), y, w, 6, "#fbdc9a", .4)
    s += path("M985 600V330l-125 235z", "#f3ece0") + path("M1000 600V300l150 280z", "#c9423f") + rect(988, 290, 7, 325, "#0a1d2b")
    s += path("M840 610h330l-48 58H890z", "#0a1d2b")
    return s + hills(700, 9, 60, 0, "#0d3a50") + hills(745, 10, 75, 2, "#092b3d")


def balloon(x, y, k, a, b):
    return (f'<g transform="translate({x} {y}) scale({k})">' + path("M0-100c62 0 96 44 96 92 0 56-58 92-76 128h-40c-18-36-76-72-76-128 0-48 34-92 96-92z", a)
            + path("M0-100c30 0 42 44 42 92 0 56-22 92-26 128h-32c-4-36-26-72-26-128 0-48 12-92 42-92z", b)
            + path("M-18 120l4 30h-3l-5-30zM18 120l-4 30h3l5-30z", "#1c2540") + rect(-17, 150, 34, 26, "#1c2540") + "</g>")


def balloons():
    return (sky((0, "#1d4e74"), (1, "#e5a987")) + hills(560, 40, 200, 1, "#8a7f92") + hills(630, 34, 170, 3, "#5a6480")
            + balloon(420, 260, 1.15, "#c23a4b", "#f0c987") + balloon(1090, 210, .85, "#2b8f8b", "#f3ead8") + balloon(790, 360, .6, "#d98032", "#6b2f5b")
            + hills(710, 26, 210, 5, "#2a3656"))


def aurora():
    s = sky((0, "#07142b"), (1, "#14506a")) + stars(12, 40, 380)
    for off, col, op in ((0, "#35d6a0", .3), (70, "#4be3c0", .22), (150, "#7a6cf0", .22)):
        top = [(x, 150 + off + 60 * math.sin(x / 170 + off)) for x in range(0, 1441, 20)]
        s += poly(top + [(x, y + 150 + 40 * math.sin(x / 90)) for x, y in reversed(top)], col, op)
    s += land([(0, 560), (180, 450), (330, 540), (560, 420), (780, 560), (980, 470), (1180, 570), (1440, 440)], "#0e3348")
    for x, y in ((180, 450), (560, 420), (980, 470)):
        s += poly([(x - 52, y + 32 + 6), (x, y), (x + 50, y + 32), (x + 18, y + 26), (x, y + 48), (x - 20, y + 28)], "#cfe6ea")
    s += hills(640, 18, 220, 0, "#0a2334")
    return s + "".join(pine(x, 700 + (x % 7) * 4, 120 + (x * 37) % 80, "#04121d") for x in range(-10, 1460, 74)) + rect(0, 695, 1440, 115, "#04121d")


def palm(x, y, k):
    leaves = "".join(f'<path d="M0 0c50-46 120-40 160 16-54-22-104-20-160-16z" transform="rotate({a}) scale({sx} 1)" fill="#0c2b30"/>'
                     for a, sx in ((-58, 1), (-18, 1), (22, 1), (58, -1), (18, -1), (-22, -1)))
    return (f'<g transform="translate({x} {y}) scale({k})">' + path("M-8 0c6 110-8 220-44 330h34C10 220 18 110 8 0z", "#0c2b30") + leaves + "</g>")


def island():
    return (sky((0, "#143f5c"), (.65, "#e79a7a")) + circle(900, 440, 110, "#ffe0a3") + rect(0, 520, 1440, 290, "#17667a")
            + "".join(rect(900 - w / 2, y, w, 6, "#ffe0a3", .4) for y, w in ((535, 200), (560, 150), (586, 180), (614, 110)))
            + path("M-60 810c60-130 260-190 520-160 180 20 290 90 330 160z", "#0c2b30")
            + palm(330, 330, 1) + palm(510, 400, .78) + hills(765, 8, 70, 1, "#0f4a5c"))


def planet():
    return (sky((0, "#0d0b26"), (1, "#3d2360")) + stars(21, 90, 780) + circle(1000, 330, 190, "#d9795d")
            + '<clipPath id="p"><circle cx="1000" cy="330" r="190"/></clipPath><g clip-path="url(#p)">'
            + rect(800, 215, 400, 34, "#eda36f") + rect(800, 300, 400, 52, "#b9574f") + rect(800, 410, 400, 26, "#eda36f")
            + path("M1060 140a190 190 0 0 1 0 380a240 240 0 0 0 0-380z", "#7c3450", .6) + "</g>"
            + '<path d="M790 400C700 470 830 470 1010 400S1290 210 1195 262" fill="none" stroke="#f3dcae" stroke-width="13" stroke-linecap="round" opacity=".9"/>'
            + circle(380, 220, 40, "#8d86c9") + circle(368, 208, 9, "#6a62ab") + circle(394, 232, 12, "#6a62ab") + circle(396, 204, 5, "#6a62ab")
            + hills(660, 30, 160, 2, "#2a1a4d") + hills(720, 24, 190, 4, "#160e30"))


def windmill():
    s = sky((0, "#24507a"), (.75, "#eebc8f")) + circle(330, 330, 66, "#fff0c4") + hills(560, 14, 260, 1, "#5b8076")
    s += path("M1010 610l26-250h88l26 250z", "#5a3040") + path("M1086 360h38l26 250h-52z", "#43222f") + path("M1026 360c8-50 100-50 108 0z", "#2c1722")
    s += '<g transform="translate(1080 350) rotate(20)">' + "".join(
        f'<g transform="rotate({a})">' + rect(-4, -190, 8, 190, "#2c1722") + rect(4, -186, 40, 130, "#f4e6d2") + "</g>" for a in (0, 90, 180, 270)) + "</g>"
    s += circle(1080, 350, 12, "#2c1722")
    vx, vy = 720, 570
    cols = ["#8a2439", "#a3582a", "#5f2352", "#8c6d24", "#8a2439", "#6d2b5b"]
    s += rect(0, 590, 1440, 220, "#2c5a49")
    for i, x in enumerate(range(-1500, 2900, 200)):
        t = (600 - vy) / (810 - vy)
        s += poly([(vx + (x - vx) * t, 600), (vx + (x + 120 - vx) * t, 600), (x + 120, 810), (x, 810)], cols[i % 6])
    return s


SCENES = [("lighthouse", "Drawn lighthouse", lighthouse), ("lighthouse-sunset", "Drawn lighthouse, sunset", lighthouse_sunset),
          ("peaks", "Drawn peaks", peaks), ("dunes", "Drawn dunes", dunes), ("forest", "Drawn forest", forest), ("city", "Drawn city", city),
          ("sailboat", "Drawn sailboat", sailboat), ("balloons", "Drawn balloons", balloons), ("aurora", "Drawn aurora", aurora),
          ("island", "Drawn island", island), ("planet", "Drawn planet", planet), ("windmill", "Drawn windmill", windmill)]

if __name__ == "__main__":
    OUT.mkdir(parents=True, exist_ok=True)
    for file, _, draw in SCENES:
        (OUT / f"{file}.svg").write_text('<svg xmlns="http://www.w3.org/2000/svg" width="1440" height="810" viewBox="0 0 1440 810">' + draw() + "</svg>\n")
    print(len(SCENES), "scenes")
