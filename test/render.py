# Usage: render.py out.png frame1.txt [frame2.txt ...]  - draws recorded frames side by side
import sys
from PIL import Image, ImageDraw, ImageFont
FONT = '/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf'
def col(h): v = int(h, 16); return (v >> 24, (v >> 16) & 255, (v >> 8) & 255, v & 255)
def frame(path):
    scr = [Image.new('RGBA', (400, 240), (0, 0, 0, 255)), Image.new('RGBA', (320, 240), (0, 0, 0, 255))]
    cur = 0
    for line in open(path):
        p = line.rstrip('\n').split(' ')
        if p[0] == 'S': cur = int(p[1]); continue
        img = scr[cur]; layer = Image.new('RGBA', img.size, (0, 0, 0, 0)); d = ImageDraw.Draw(layer)
        if p[0] == 'R':
            x, y, w, h = map(float, p[1:5])
            if w >= 1 and h >= 1: d.rectangle([x, y, x + w - 1, y + h - 1], fill=col(p[5]))
        elif p[0] == 'G':
            x, y, w, h = map(float, p[1:5]); a, b = col(p[5]), col(p[6])
            for i in range(int(h)):
                t = i / max(h - 1, 1); d.line([x, y + i, x + w, y + i], fill=tuple(int(a[k] + (b[k] - a[k]) * t) for k in range(4)))
        elif p[0] == 'E':
            x, y, w, h = map(float, p[1:5]); d.ellipse([x, y, x + w, y + h], fill=col(p[5]))
        elif p[0] == 'T':
            x, y, px = map(float, p[1:4]); c = col(p[4]); a = int(p[5]); s = ' '.join(p[6:])
            f = ImageFont.truetype(FONT, max(int(px * 0.82), 6)); w = d.textlength(s, font=f)
            d.text((x - (w / 2 if a == 1 else w if a == 2 else 0), y + px * 0.08), s, font=f, fill=c)
        elif p[0] == 'P':
            pts = list(map(float, p[1:7])); d.polygon([(pts[0], pts[1]), (pts[2], pts[3]), (pts[4], pts[5])], fill=col(p[7]))
        elif p[0] == 'I':
            tid, tw, th = map(int, p[1:4]); x, y, w, h = map(float, p[4:8]); dim = int(p[8])
            raw = open(f'/tmp/gfxrec/{tid}.rgba', 'rb').read()
            s = Image.frombytes('RGBA', (tw, th), raw).resize((max(int(w), 1), max(int(h), 1)), Image.BILINEAR)
            if dim:
                px = s.load()
                for i in range(s.width):
                    for j in range(s.height):
                        r, g, b_, al = px[i, j]; px[i, j] = (r * 35 // 100 + 26, g * 35 // 100 + 26, b_ * 35 // 100 + 26, al)
            layer.paste(s, (int(x), int(y)), s)
        elif p[0] == 'J':
            tid, tw, th = map(int, p[1:4]); u0, v0, u1, v1, x, y, w, h, al = map(float, p[4:13])
            raw = open(f'/tmp/gfxrec/{tid}.rgba', 'rb').read()
            s = Image.frombytes('RGBA', (tw, th), raw).crop((int(u0 * tw), int(v0 * th), max(int(u1 * tw), int(u0 * tw) + 1), max(int(v1 * th), int(v0 * th) + 1)))
            s = s.resize((max(int(w), 1), max(int(h), 1)), Image.BILINEAR)
            if al < 1:
                a = s.getchannel('A').point(lambda v: int(v * al)); s.putalpha(a)
            layer.paste(s, (int(x), int(y)), s)
        scr[cur] = Image.alpha_composite(img, layer)
    out = Image.new('RGB', (400, 488), (70, 70, 70))
    out.paste(scr[0].convert('RGB'), (0, 0)); out.paste(scr[1].convert('RGB'), (40, 248))
    return out
frames = [frame(p) for p in sys.argv[2:]]
sheet = Image.new('RGB', (len(frames) * 410, 488), (40, 40, 40))
for i, f in enumerate(frames): sheet.paste(f, (i * 410, 0))
sheet.save(sys.argv[1])
