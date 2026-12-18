"""Bake the pixel art sheets. Run with Python 3 and Pillow. The font is an independent asset."""
from math import cos, sin, tau, hypot
from pathlib import Path

from PIL import Image, ImageDraw

OUT = Path(__file__).resolve().parents[1] / "resources"
NEAREST = Image.Resampling.NEAREST
INK = "#0a192b"
MINT = "#63ffc2"
GOLD = "#ffc752"
CREAM = "#f0fae8"
RED = "#ff495d"
EDGE = "#092e34"
RIM = (255, 0, 0, 0)
TINT = (0, 0, 0, 255)
LIGHT = (0, 255, 0, 0)
GLOSS = (0, 0, 255, 0)
PLAIN = (0, 0, 0, 0)


class Tile:
    def __init__(self):
        self.color = Image.new("RGBA", (32, 32))
        self.mask = Image.new("RGBA", (32, 32))

    def draw(self, shape, coords, color, material=PLAIN):
        for image, fill in ((self.color, color), (self.mask, material)):
            getattr(ImageDraw.Draw(image), shape)(coords, fill=fill)

    def box(self, coords, *paint):
        self.draw("rectangle", coords, *paint)

    def oval(self, coords, *paint):
        self.draw("ellipse", coords, *paint)

    def poly(self, coords, *paint):
        self.draw("polygon", coords, *paint)

    def star(self, x, y, r):
        self.box((x-r, y, x+r, y), "#fff89a", LIGHT)
        self.box((x, y-r, x, y+r), "#fff89a", LIGHT)
        self.box((x, y, x, y), "white", GLOSS)


def head(kind, frame, phase):
    tile = Tile()
    eat, dead = kind == 2, kind == 3
    breath = round(sin(phase))
    jaw = round(3 * sin(phase / 2)) if eat else 0
    tile.box((0, 5, 10, 26), EDGE)
    tile.box((0, 6, 10, 25), "#9df373", TINT)
    tile.box((0, 6, 10, 8), "#b0ff9b", RIM)
    tile.box((0, 23, 10, 25), "#4c9b68", TINT)
    tile.oval((2, 1+breath, 29+jaw, 30-breath), EDGE)
    tile.oval((3, 2+breath, 28+jaw, 28-breath), "#489755", TINT)
    tile.oval((3, 2+breath, 28+jaw, 25), "#b8f65c", TINT)
    tile.oval((6, 3+breath, 24, 17), "#c5ff91", TINT)
    tile.box((11, 3+breath, 19, 4+breath), "#d2ff92", RIM)
    tile.box((8, 5+breath, 10, 5+breath), CREAM, RIM)
    tile.oval((8, 13, 11, 16), "#83cf45", TINT)
    tile.box((6, 17, 7, 18), "#81ce47", TINT)
    if eat:
        tile.oval((22, 14-jaw, 31, 17+jaw), "#692242")
        tile.oval((25, 15, 30, 17+jaw), RED)
    elif not dead:
        length = round((1 + cos(phase)) * 2) if kind else 0
        if length:
            tile.box((26, 15, 26+length, 16), RED)
            for y in (14, 17):
                tile.box((26+length, y, 27+length, y), RED)
    for y in (9, 22):
        tile.oval((11, y+1, 14, y+3), "#ff955d")
        if dead:
            for i in range(6):
                for dy in (i-3, 2-i):
                    tile.box((15+i, y+dy, 16+i, y+dy), INK)
        elif frame == 5 and not eat:
            tile.box((14, y, 21, y+1), EDGE)
        else:
            tile.oval((13, y-5, 22, y+4), EDGE)
            tile.oval((14, y-4, 21, y+3), CREAM)
            tile.oval((16, y-3, 21, y+2), INK)
            tile.box((18, y-2, 19, y-1), "white", GLOSS)
        tile.box((25, 12 if y == 9 else 18, 26, 13 if y == 9 else 19), EDGE)
    if dead:
        tile.star(6 + frame, 4 + round(2*sin(phase)), 2)
    return tile


def body(kind, frame, phase):
    tile = Tile()
    # Bake four elbow orientations. Highlights stay on top of horizontal
    # segments and on the left of vertical ones across each joint.
    elbow = kind in (5, 10, 11, 12)
    left, up = kind in (10, 12), kind in (11, 12)
    for x in range(32):
        for y in range(32):
            if kind == 6:
                center = 15.5 + 3 * (1-x/31) * sin(phase+x/8)
                d = (y-center) * 11 / (1 + 10 * min(1, x/27))
            elif elbow:
                dx = -0.5-x if left else 31.5-x
                dy = -0.5-y if up else 31.5-y
                radius = hypot(dx, dy)
                d = 16 - radius
            else:
                d = y-15.5
            if abs(d) >= 11:
                continue
            edge = abs(d) > 9.8
            if elbow:
                d *= max(-1, min(1, (dx+dy)/radius))
            paint = ("#9df373", TINT)
            if edge:
                paint = (EDGE, PLAIN)
            elif d < -7:
                paint = ("#b0ff9b", RIM)
            elif d > 7:
                paint = ("#4c9b68", TINT)
            elif d > 4:
                paint = ("#69c867", TINT)
            elif d < -4:
                paint = ("#baff7b", TINT)
            tile.color.putpixel((x, y), tuple(bytes.fromhex(paint[0][1:]))+(255,))
            tile.mask.putpixel((x, y), paint[1])
    x, y = (11 if left else 20, 11 if up else 20) if elbow else (16, 16)
    if kind != 6:
        tile.poly([(x-9,y-1), (x,y-6), (x+9,y-1), (x,y+5)], "#5cbc59", TINT)
        tile.poly([(x-6,y-2), (x,y-5), (x+6,y-2), (x,y+2)], "#d6ff90", TINT)
        sx = x - 6 + 2*frame
        tile.box((sx, y-3, sx+1, y-2), "#efffb2", GLOSS)
    else:
        tile.oval((17, 14, 21, 17), "#d6ff90", TINT)
    return tile


def apple(kind, frame, phase):
    tile = Tile()
    if kind == 9:
        for i in range(8):
            a = tau*i/8 + phase/12
            r = 13+frame/3
            tile.star(round(15.5+r*cos(a)), round(15.5+r*sin(a)), max(0, 2-frame//4))
        return tile
    y = round(1.5*sin(phase))
    tile.poly([(13, 9+y), (12, 1+y), (15, 2+y), (17, 9+y)], "#bd653b")
    tile.poly([(16, 7+y), (18, 2+y), (25, 1+y), (23, 6+y)], "#31b06a")
    tile.poly([(17, 6+y), (18, 2+y), (25, 1+y)], "#baff65")
    for x in (3, 11):
        tile.oval((x-1, 6+y, x+17, 28+y), "#78183f")
    for x in (3, 11):
        tile.oval((x, 7+y, x+16, 27+y), "#cb1844")
    tile.oval((4, 8+y, 26, 24+y), "#ff384c")
    tile.oval((4, 8+y, 17, 21+y), "#ff6462")
    tile.oval((16, 8+y, 25, 13+y), "#ff5a61")
    tile.box((6, 16+y, 7, 18+y), "#ff9a83")
    tile.box((9, 11+y, 11, 14+y), "white", GLOSS)
    tile.box((12, 11+y, 13, 12+y), "white", GLOSS)
    tile.box((21, 22+y, 23, 23+y), "#ff795d")
    if kind == 8:
        tile.star(23, 9+y, round(3*sin(phase/2)))
    return tile


def apple_tree(phase):
    tree = Image.new("RGBA", (64, 64))
    draw = ImageDraw.Draw(tree)
    draw.ellipse((6, 47, 57, 61), "#091e27")
    draw.ellipse((10, 46, 53, 58), "#286345")
    draw.polygon([(14, 55), (24, 48), (26, 31), (39, 31), (40, 48),
                  (50, 55), (36, 54), (31, 58), (27, 54)], "#854137", "#381e31")
    draw.polygon([(20, 53), (27, 47), (28, 35), (34, 35), (30, 51)], "#ed9950")
    draw.line([(36, 42), (36, 49), (41, 52)], "#b96139", 2)
    # Each cluster carries its fruit. The upper branches bend furthest.
    clusters = [(32, 17, 15), (16, 25, 13), (47, 25, 14),
                (14, 34, 11), (49, 34, 11), (31, 31, 14)]
    offsets = []
    for x, y, r in clusters:
        sway = sin(phase + (y-17)*0.035)
        dx = round((47-y)*0.115*sway)
        dy = round((x-32)*0.055*sway)
        offsets.append((dx, dy))
        x, y = x+dx, y+dy
        draw.ellipse((x-r, y-r, x+r, y+r), "#084237")
        draw.ellipse((x-r+1, y-r+1, x+r-1, y+r-3), "#168053")
        draw.ellipse((x-r+2, y-r+1, x+r-4, y+3), "#43bf58")
        draw.arc((x-r+3, y-r+2, x+r-5, y+3), 193, 268, "#b9ed58", 2)
    fruit = apple(7, 0, 0).color.resize((12, 12), NEAREST)
    for branch, x, y in [(0, 25, 5), (1, 8, 19), (2, 42, 16), (5, 25, 26), (4, 46, 31)]:
        dx, dy = offsets[branch]
        tree.alpha_composite(fruit, (x+dx, y+dy))
    return tree


def sheets():
    sprites = Image.new("RGBA", (1024, 1024))
    masks = Image.new("RGBA", sprites.size)
    for row, count in enumerate((8, 8, 8, 16, 8, 8, 8, 12, 12, 12, 8, 8, 8)):
        paint = head if row < 4 else apple if 7 <= row <= 9 else body
        for i in range(count):
            tile = paint(row, i, tau*i/count)
            pos = (64*i, 64*row)
            sprites.paste(tile.color.resize((64, 64), NEAREST), pos)
            masks.paste(tile.mask.resize((64, 64), NEAREST), pos)
    for i in range(16):
        sprites.paste(apple_tree(tau*i/16), (64*i, 13*64))
    sprites.save(OUT / "sprites.png")
    masks.save(OUT / "materials.png")


def interface():
    canvas = Image.new("RGB", (1280, 800))
    draw = ImageDraw.Draw(canvas)
    for y in range(800):
        t = 1-y/800
        draw.line((0,y,1279,y), tuple(round(v+t*k) for v,k in zip((9,16,26),(3,6,9))))
    cell = 36
    w, h = 33 * cell, 17 * cell
    left, top = (canvas.width - w) // 2, 416 - h // 2
    right, bottom = left+w, top+h
    draw.rounded_rectangle((left-6,top-6,right+5,bottom+5), 9, "#34565f", "#526275", 2)
    draw.rounded_rectangle((left-3,top-3,right+2,bottom+2), 6, INK, "#2e8874")
    for x in range(w):
        for y in range(h):
            k = 1 - 0.72*((x/w-0.5)**2+(y/h-0.5)**2)
            check = (x//cell + y//cell) % 2
            dot = (13, 22, 14) if x%cell in (0,cell-1) and y%cell in (0,cell-1) else (0, 0, 0)
            canvas.putpixel((left+x,top+y), tuple(round(v*k+a*check)+d for v,a,d in zip((31,71,44),(3,5,2),dot)))
    for x in (left-4, right-2):
        for y in (top-4, bottom-2):
            draw.rectangle((x,y,x+5,y+3), MINT)
    # The wordmark mascot and crown are part of the fixed chrome.
    draw.line([(80,27),(52,27),(52,38),(76,38),(76,51),(48,51)], "#319b7d", 8, joint="curve")
    draw.line([(80,24),(52,24),(52,35),(76,35),(76,48),(48,48)], MINT, 8, joint="curve")
    draw.rounded_rectangle((64,16,84,31), 5, "#ceff5c")
    draw.rectangle((76,19,79,22), INK)
    draw.rectangle((83,26,91,28), RED)
    for x in (328, 842, 1056):
        draw.line((x,17,x,54), "#323c41", 2)
    draw.polygon([(1101,24),(1110,33),(1118,20),(1126,33),(1135,24),(1132,44),(1104,44)], GOLD)
    draw.rectangle((1104,46,1132,49), GOLD)
    draw.rectangle((1116,33,1120,37), "#fc7049")
    for x,n in ((72,4),(308,5),(474,1),(616,1),(806,1),(990,1),(1160,3)):
        w = n*6+8
        draw.rounded_rectangle((x-w,749,x+w-1,782), 6, "#223345", "#425262", 2)
        draw.line((x-w+5,779,x+w-6,779), "#334455", 2)
    for i,(dx,dy) in enumerate(((-1,0),(0,-1),(0,1),(1,0))):
        x = 117+i*15
        draw.line((x-dx*5,766-dy*5,x+dx*5,766+dy*5), CREAM, 2)
        for side in (-4,4):
            draw.line((x+dx*5,766+dy*5,x+dy*side,766+dx*side), CREAM, 2)
    canvas.save(OUT / "canvas.png")

    # Gray values select ink, outline or accent in the shader.
    ui = Image.new("RGBA", (512, 256))
    draw = ImageDraw.Draw(ui)
    draw.rounded_rectangle((0,0,415,171), 16, INK, "white", 3)
    draw.rounded_rectangle((0,176,295,181), 3, "white")
    draw.rectangle((147,184,148,188), "white")
    draw.rounded_rectangle((300,176,315,195), 4, "white")
    draw.rectangle((306,181,309,190), INK)
    draw.polygon([(320,176),(320,199),(337,187)], "white")
    ui.save(OUT / "ui.png")


if __name__ == "__main__":
    sheets()
    interface()
