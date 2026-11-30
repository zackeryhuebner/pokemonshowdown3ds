"""Draws the HOME menu icon (48x48), banner (256x128) and banner jingle for PMSD3ds.
Original artwork: two lightning bolts over a purple night sky."""
import math, random, struct, wave, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = sys.argv[1] if len(sys.argv) > 1 else "meta"
TOP, BOTTOM = (44, 32, 92), (120, 70, 160)
GOLD, GOLD_DARK, WHITE = (255, 214, 64), (196, 120, 20), (255, 255, 255)

def sky(w, h, seed):
    img = Image.new("RGBA", (w, h))
    px = img.load()
    for y in range(h):
        t = y / (h - 1)
        c = tuple(int(TOP[i] + (BOTTOM[i] - TOP[i]) * t) for i in range(3))
        for x in range(w):
            px[x, y] = c + (255,)
    rnd = random.Random(seed)
    d = ImageDraw.Draw(img)
    for _ in range(w * h // 60):
        x, y = rnd.randrange(w), rnd.randrange(h)
        a = rnd.randrange(90, 255)
        d.point((x, y), fill=(255, 255, 255, a))
    return img

def bolt(points, scale, dx, dy):
    return [(dx + x * scale, dy + y * scale) for x, y in points]

# a zig-zag bolt in a 10x20 box
BOLT = [(6, 0), (1, 11), (4.6, 11), (2.4, 20), (9, 7.5), (5.4, 7.5), (8, 0)]

def draw_bolts(img, scale, centers):
    glow = Image.new("RGBA", img.size, (0, 0, 0, 0))
    g = ImageDraw.Draw(glow)
    shapes = [bolt(BOLT, scale, cx - 5 * scale, cy - 10 * scale) for cx, cy in centers]
    for s in shapes: g.polygon(s, fill=(255, 220, 90, 200))
    glow = glow.filter(ImageFilter.GaussianBlur(scale * 1.6))
    img.alpha_composite(glow)
    d = ImageDraw.Draw(img)
    for s in shapes:
        d.polygon([(x + scale * 0.6, y + scale * 0.6) for x, y in s], fill=GOLD_DARK)
        d.polygon(s, fill=GOLD, outline=(120, 70, 10))
    return img

def rounded(img, r):
    mask = Image.new("L", img.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, img.size[0] - 1, img.size[1] - 1), r, fill=255)
    out = Image.new("RGBA", img.size, (0, 0, 0, 0))
    out.paste(img, (0, 0), mask)
    return out

def font(size):
    for f in ("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", "/usr/share/fonts/dejavu/DejaVuSans-Bold.ttf"):
        try: return ImageFont.truetype(f, size)
        except OSError: pass
    return ImageFont.load_default()

# icon: drawn at 4x, scaled down for clean edges
S = 4
icon = sky(48 * S, 48 * S, 3)
draw_bolts(icon, 1.55 * S, [(17 * S, 24 * S), (31 * S, 24 * S)])
icon = rounded(icon, 8 * S).resize((48, 48), Image.LANCZOS)
icon.save(f"{OUT}/icon.png")

# banner: shown on the top screen when the icon is selected
banner = sky(256, 128, 5)
d = ImageDraw.Draw(banner)
draw_bolts(banner, 2.8, [(30, 64), (60, 64)])
d = ImageDraw.Draw(banner)
f1, f2 = font(28), font(15)
d.text((86, 36), "PMSD", font=font(30), fill=WHITE, stroke_width=2, stroke_fill=(30, 20, 60))
x3 = 86 + d.textlength("PMSD", font=font(30)) + 4
d.text((x3, 44), "3ds", font=font(24), fill=GOLD, stroke_width=2, stroke_fill=(90, 50, 10))
d.text((90, 80), "Showdown client", font=f2, fill=(220, 210, 255))
banner.save(f"{OUT}/banner.png")

# jingle: two rising chimes, 1.2 s, 16-bit mono 22050 Hz (bannertool accepts WAV up to 3 s)
rate, dur = 22050, 1.2
frames = bytearray()
notes = [(0.0, 659.25), (0.14, 987.77), (0.28, 1318.5)]
for i in range(int(rate * dur)):
    t = i / rate
    v = 0.0
    for start, f in notes:
        if t >= start:
            u = t - start
            v += math.sin(2 * math.pi * f * u) * math.exp(-u * 4.5) * 0.28
            v += math.sin(4 * math.pi * f * u) * math.exp(-u * 7) * 0.06
    frames += struct.pack("<h", int(max(-1, min(1, v)) * 32000))
with wave.open(f"{OUT}/jingle.wav", "wb") as w:
    w.setnchannels(1); w.setsampwidth(2); w.setframerate(rate); w.writeframes(bytes(frames))
print("wrote", OUT)
