"""Draws the HOME menu icon (48x48) and banner (256x128) for PMSD3ds.
Original artwork: a 3DS with a lightning bolt on its top screen, over a purple night sky.
The banner jingle (meta/jingle.wav) is a sound file, not drawn here: a 3-second clip, 22050 Hz mono,
at most 3 s for bannertool. `--chimes` writes the old synthesized chimes instead."""
import math, random, struct, wave, sys
from PIL import Image, ImageDraw, ImageFilter, ImageFont

OUT = next((a for a in sys.argv[1:] if not a.startswith("--")), "meta")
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

def emblem(size):
    """a 3DS, opened: a bolt on the top screen, buttons and circle pad on the bottom half"""
    S = 4; W = size * S
    im = Image.new("RGBA", (W, W), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    body, edge = (235, 236, 245), (60, 50, 90)
    d.rounded_rectangle((W*.12, W*.10, W*.88, W*.50), W*.07, fill=body, outline=edge, width=S*2)
    d.rounded_rectangle((W*.20, W*.16, W*.80, W*.44), W*.03, fill=(40, 70, 170))
    d.rounded_rectangle((W*.12, W*.54, W*.88, W*.92), W*.07, fill=body, outline=edge, width=S*2)
    d.rounded_rectangle((W*.30, W*.60, W*.70, W*.86), W*.02, fill=(70, 100, 190))
    d.ellipse((W*.17, W*.62, W*.26, W*.71), fill=(120, 120, 140))
    buttons = [((.80, .64), (220, 60, 60)), ((.76, .70), (60, 160, 220)), ((.84, .70), (60, 200, 90)), ((.80, .76), (240, 200, 40))]
    for (x, y), c in buttons:
        d.ellipse((W*(x-.025), W*(y-.025), W*(x+.025), W*(y+.025)), fill=c)
    draw_bolts(im, W * 0.0115, [(W * .5, W * .30)])
    return im.resize((size, size), Image.LANCZOS)

# icon: drawn at 4x, scaled down for clean edges
S = 4
icon = sky(48 * S, 48 * S, 3)
e = emblem(40 * S)
icon.alpha_composite(e, ((48 * S - e.width) // 2, (48 * S - e.height) // 2))
icon = rounded(icon, 8 * S).resize((48, 48), Image.LANCZOS)
icon.save(f"{OUT}/icon.png")

# banner: shown on the top screen when the icon is selected
banner = sky(256, 128, 5)
e = emblem(84)
banner.alpha_composite(e, (8, (128 - e.height) // 2))
d = ImageDraw.Draw(banner)
d.text((98, 36), "PMSD", font=font(30), fill=WHITE, stroke_width=2, stroke_fill=(30, 20, 60))
x3 = 98 + d.textlength("PMSD", font=font(30)) + 4
d.text((x3, 44), "3ds", font=font(24), fill=GOLD, stroke_width=2, stroke_fill=(90, 50, 10))
d.text((100, 80), "Showdown client", font=font(15), fill=(220, 210, 255))
banner.save(f"{OUT}/banner.png")
print("wrote", OUT)

if "--chimes" not in sys.argv:
    sys.exit(0)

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
