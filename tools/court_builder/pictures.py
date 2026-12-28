"""The courts' pictures, drawn here: nothing is taken from Remix's files or Melee's disc. Everything is drawn larger and
brought down, so edges are smooth."""
import math

import numpy as np
from PIL import Image, ImageDraw, ImageFilter, ImageFont

FONTS = 'C:/Windows/Fonts/'
PURPLE, NAVY = (62, 44, 140), (24, 18, 62)
S = 3   # drawn this much larger


def rng(k): return np.random.default_rng(k)
def out(im, w, h): return np.asarray(im.resize((w, h), Image.LANCZOS))
def font(name, size): return ImageFont.truetype(FONTS + name, size)


def noise(w, h, step, seed, wrap=True):
    """Soft noise, -1 to 1, that tiles."""
    a = rng(seed).uniform(-1, 1, (max(1, h // step[1]), max(1, w // step[0])))
    im = np.pad(a, 2, 'wrap')
    b = Image.fromarray((im * 127 + 128).astype(np.uint8)).resize((im.shape[1] * step[0], im.shape[0] * step[1]), Image.BICUBIC)
    b = np.asarray(b, float)[2 * step[1]:2 * step[1] + h, 2 * step[0]:2 * step[0] + w]
    return (b - 128) / 127


def wood(w, h, plank, seed):
    """Boards along x, plank pixels wide."""
    r = rng(seed)
    a = np.zeros((h, w, 3))
    y = 0
    while y < h:
        x = -int(r.integers(0, w // 2))
        while x < w:
            n = int(r.integers(w // 4, w // 2))
            t = r.normal(0, 1)
            a[y:y + plank, max(x, 0):x + n] = np.array((206, 146, 82)) * (1 + .055 * t) + np.array((3, 0, -4)) * t
            if 0 <= x < w: a[y:y + plank, x:x + 2] *= .72
            x += n
        a[y:y + 1] *= .74
        y += plank
    grain = noise(w, h, (96, 2), seed + 1) * .055 + noise(w, h, (24, 1), seed + 2) * .03
    return a * (1 + grain[..., None])


def basketball_floor(w=512, h=256):
    """A quarter of the playing floor: x from the middle to the end line, y from the middle to the side line.
    A real court's lines (47 by 25 feet)."""
    W, H = w * S, h * S
    im = Image.fromarray(np.clip(wood(W, H, 10 * S, 5), 0, 255).astype(np.uint8))
    fx, fy = W / 47, H / 25
    tint = Image.new('RGBA', (W, H)); d = ImageDraw.Draw(tint)
    def box(x0, y0, x1, y1): return [x0 * fx, y0 * fy, x1 * fx, y1 * fy]
    lw = int(.42 * fx)
    d.rectangle(box(28, -1, 48, 8), fill=PURPLE + (232,))                                # the key
    d.ellipse(box(22, -6, 34, 6), fill=(196, 30, 34, 225)); d.rectangle(box(28, -1, 48, 8), fill=PURPLE + (232,))
    d.ellipse(box(-6, -6, 6, 6), fill=(196, 30, 34, 235))
    white = (250, 250, 252, 255)
    d.rectangle(box(28, -1, 60, 8), outline=white, width=lw)
    d.ellipse(box(22, -6, 34, 6), outline=white, width=lw)
    d.ellipse(box(-6, -6, 6, 6), outline=white, width=lw)
    d.ellipse(box(-2, -2, 2, 2), fill=white)
    c = 47 - 5.25
    a = math.degrees(math.asin(22 / 23.75))
    d.arc(box(c - 23.75, -23.75, c + 23.75, 23.75), 180 - a, 180 + a, fill=white, width=lw)
    x3 = c - math.sqrt(23.75 ** 2 - 22 ** 2)
    d.rectangle([x3 * fx, 22 * fy - lw, W, 22 * fy], fill=white)
    d.arc(box(c - 4, -4, c + 4, 4), 90, 270, fill=white, width=lw)
    for k in (7, 8, 11, 14):                                                              # the marks along the key
        d.rectangle([(47 - k) * fx, 8 * fy, (47 - k) * fx + lw, 8.7 * fy], fill=white)
    d.rectangle([0, 0, lw // 2, H], fill=white)                                           # half way
    d.rectangle([W - lw, 0, W, H], fill=white); d.rectangle([0, H - lw, W, H], fill=white)
    base = np.asarray(im, float)
    t = np.asarray(tint, float); k = t[..., 3:] / 255
    paint = t[..., :3] * (base.mean(-1, keepdims=True) / base.mean() * .35 + .65)         # the boards show through
    return out(Image.fromarray(np.clip(base * (1 - k) + paint * k, 0, 255).astype(np.uint8)), w, h)


def soccer_floor(w=512, h=256):
    """A quarter of the pitch, mown in bands."""
    W, H = w * 2, h * 2
    n = noise(W, H, (3, 3), 9) * .10 + noise(W, H, (2, 6), 10) * .09 + noise(W, H, (64, 64), 11) * .05
    g = np.zeros((H, W, 3)); g[:] = (62, 142, 40)
    band = (np.arange(W) * 6 // W) % 2
    g *= (1 + n)[..., None] * np.where(band, 1.09, .93)[None, :, None]
    im = Image.fromarray(np.clip(g, 0, 255).astype(np.uint8))
    tint = Image.new('L', (W, H)); d = ImageDraw.Draw(tint)
    fx, fy = W / 52.5, H / 34
    lw = int(.62 * fx)
    def box(x0, y0, x1, y1): return [x0 * fx, y0 * fy, x1 * fx, y1 * fy]
    d.rectangle(box(36, -5, 60, 20.2), outline=235, width=lw)
    d.rectangle(box(47, -5, 60, 9.2), outline=235, width=lw)
    d.ellipse(box(41.5 - .8, -.8, 41.5 + .8, .8), fill=235)
    a = math.degrees(math.acos(5.5 / 9.15))
    d.arc(box(41.5 - 9.15, -9.15, 41.5 + 9.15, 9.15), 180 - a, 180 + a, fill=235, width=lw)
    d.ellipse(box(-9.15, -9.15, 9.15, 9.15), outline=235, width=lw)
    d.ellipse(box(-.9, -.9, .9, .9), fill=235)
    d.arc(box(51.5, 33, 53.5, 35), 180, 270, fill=235, width=lw)
    d.rectangle([0, 0, lw // 2, H], fill=235); d.rectangle([W - lw, 0, W, H], fill=235); d.rectangle([0, H - lw, W, H], fill=235)
    k = np.asarray(tint, float)[..., None] / 255 * (.9 + .5 * n)[..., None]
    b = np.asarray(im, float)
    return out(Image.fromarray(np.clip(b * (1 - k) + 246 * k, 0, 255).astype(np.uint8)), w, h)


def words(text, w, h, size, name='impact.ttf', fg=(255, 255, 255), bg=PURPLE, edge=(20, 12, 60), slant=.12, spread=0):
    """A painted sign: the words in the middle on the colour, with a thin line around."""
    W, H = w * S, h * S
    im = Image.new('RGB', (W, H), bg); d = ImageDraw.Draw(im)
    f = font(name, int(size * S))
    layer = Image.new('L', (W, H)); e = ImageDraw.Draw(layer)
    if spread:
        for i, ch in enumerate(text):
            e.text((W * (i + .5) / len(text), H / 2), ch, 255, f, 'mm')
    else:
        e.text((W / 2, H / 2), text, 255, f, 'mm')
    layer = layer.transform((W, H), Image.AFFINE, (1, slant, -slant * H / 2, 0, 1, 0), Image.BICUBIC)
    fat = layer.filter(ImageFilter.MaxFilter(2 * S + 1))
    im.paste(edge, (int(1.2 * S), int(1.6 * S)), fat); im.paste(edge, (0, 0), fat); im.paste(fg, (0, 0), layer)
    a = np.asarray(im, float)
    a = a * (1 + .03 * noise(W, H, (12, 12), 3))[..., None]
    return out(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)), w, h)


def lamps(w=128, h=128):
    """The front edge: a steel rail, a dark band with a round lamp, a blue foot. One lamp a tile."""
    W, H = w * S, h * S
    a = np.zeros((H, W, 3)); y = np.linspace(0, 1, H)[:, None]
    a[:] = (17, 17, 24)
    def bar(y0, y1, c0, c1):
        k = np.clip((y - y0) / (y1 - y0), 0, 1); s = np.sin(k * math.pi) ** .6
        m = (y[:, 0] >= y0) & (y[:, 0] < y1)
        a[m] = (np.array(c0) * (1 - s) + np.array(c1) * s)[m][:, None].repeat(W, 1).reshape(-1, W, 3) if False else \
            np.repeat((np.array(c0)[None] * (1 - s) + np.array(c1)[None] * s)[m][:, None], W, 1)
    bar(0, .17, (92, 94, 104), (236, 238, 244)); bar(.17, .22, (8, 8, 12), (20, 20, 28))
    bar(.80, .84, (120, 122, 134), (220, 222, 230)); bar(.84, 1.001, (16, 12, 46), (58, 44, 132))
    yy, xx = np.mgrid[0:H, 0:W]
    r = np.hypot(xx - W / 2 + .5, yy - H * .51) / W
    for x0 in (0,):                                                                        # small rivets beside it
        q = np.hypot((xx % W) - 6 * S, yy - H * .51) / S
        a[q < 2.6] = (90, 92, 104)
    glow = np.exp(-np.maximum(r - .19, 0) * 15)[..., None] * (yy[..., None] > H * .22) * (yy[..., None] < H * .80)
    a += glow * np.array((120, 88, 10))
    a[(r > .195) & (r < .245)] = (150, 152, 164); a[(r > .228) & (r < .245)] = (60, 62, 72)
    lens = r <= .195
    core = np.clip(1 - r / .195, 0, 1)[..., None]
    a[lens] = (np.array((238, 158, 12)) * (1 - core) + np.array((255, 246, 176)) * core ** .7 + 0)[lens]
    hi = np.hypot(xx - W * .44, yy - H * .45) / W < .035
    a[hi] = (255, 255, 244)
    return out(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)), w, h)


def fence(w=128, h=128):
    """Chain link in front of the dark: two sets of wires over and under each other."""
    W, H = w * 4, h * 4
    a = np.zeros((H, W, 3)); a[:] = (13, 13, 18)
    y, x = np.mgrid[0:H, 0:W] / float(W)
    for turn in range(2):
        s = (x + y) if turn else (x - y)
        t = (x - y) if turn else (x + y)
        k = np.abs(((s * 2) % 1) - .5) / .5                                                  # 1 at the wire
        dist = (1 - k) * .25
        over = (np.floor(t * 2 + (s * 2 // 1) * .5 * 0) + np.floor(s * 2)) % 2 == turn
        wire = dist < .026
        shade = np.sqrt(np.clip(1 - (dist / .026) ** 2, 0, 1))
        c = (shade * 120 + 46) * (np.where(over, 1.0, .74))
        shadow = (dist < .05) & ~wire
        a[shadow] *= .55
        a[wire] = np.stack([c * .98, c, c * 1.06], -1)[wire]
    return out(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)), w, h)


def pad(color, w=128, h=128, stripe=None):
    """A padded wall panel with a seam around it, light grey to be coloured by the mesh when color is None."""
    W, H = w * 2, h * 2
    c = np.array(color or (236, 236, 236), float)
    y, x = np.mgrid[0:H, 0:W]
    e = np.minimum(np.minimum(x, W - 1 - x), np.minimum(y, H - 1 - y)) / (W * .055)
    s = np.clip(e, 0, 1) ** .5
    a = c * (.50 + .50 * s)[..., None] * (1 + .025 * noise(W, H, (5, 5), 21))[..., None]
    a += (np.exp(-((y / H - .10) / .05) ** 2) * 16 * s)[..., None]
    if stripe:
        m = (y > H * .70) & (y < H * .80); a[m] = np.array(stripe) * s[m][:, None]
    return out(Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)), w, h)


def metal(w=64, h=8):
    """A round steel post across u, lit from the left."""
    x = np.linspace(-1, 1, w)
    k = np.exp(-((x + .28) / .30) ** 2) * 150 + 78 * np.sqrt(np.clip(1 - x * x, 0, 1)) + np.exp(-((x - .80) / .10) ** 2) * 46 + 14
    a = np.stack([k * .97, k * .985, k * 1.03], -1)[None].repeat(h, 0)
    return np.clip(a, 0, 255).astype(np.uint8)


def netting(w=64, h=64, cells=2, thick=.085, square=False):
    """Net cord with nothing between: white on clear."""
    W, H = w * 4, h * 4
    y, x = np.mgrid[0:H, 0:W] / float(W)
    d = np.full((H, W), 9.0); sh = np.zeros((H, W))
    for t in range(2):
        s = (x if t else y) if square else ((x + y) if t else (x - y))
        q = np.abs(((s * cells) % 1) - .5) * 2                                               # 1 on the cord
        dd = 1 - q
        sh = np.where(dd < d, dd, sh); d = np.minimum(d, dd)
    m = d < thick * 2
    c = np.clip(255 - (d / (thick * 2)) ** 2 * 80, 0, 255)
    a = np.stack([c, c, c * 1.0, np.where(m, 255, 0)], -1)
    im = Image.fromarray(a.astype(np.uint8), 'RGBA')
    al = np.asarray(im.getchannel('A').resize((w, h), Image.BOX))
    rgb = np.asarray(Image.fromarray(c.astype(np.uint8)).resize((w, h), Image.BOX))
    return np.stack([rgb, rgb, rgb, al], -1)


def backboard(w=256, h=256):
    """White glass with a rounded edge and the red box. Clear outside."""
    W, H = w * S, h * S
    im = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    def shape(m, fill): d.rounded_rectangle([m, m, W - m, H - m], int(W * .20), fill=fill)
    shape(3 * S, (150, 26, 28, 255)); shape(9 * S, (238, 240, 246, 255))
    a = np.array(im, float); y, x = np.mgrid[0:H, 0:W] / float(W)
    sheen = np.clip(1 - np.abs((x + y * .7) % .85 - .42) / .10, 0, 1) * 9 - y * 26
    a[..., :3] += sheen[..., None] * (a[..., :1] > 200)
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8), 'RGBA'); d = ImageDraw.Draw(im)
    d.rectangle([W * .29, H * .42, W * .71, H * .80], outline=(208, 28, 30, 255), width=int(W * .030))
    return np.asarray(im.resize((w, h), Image.LANCZOS))


def scoreboard(color, w=512, h=512):
    """The board's face: the title, the clock's window, HOME and AWAY with theirs. Places as Remix's (64 x 64 there)."""
    W, H = w * 2, h * 2
    c = np.array(color, float)
    y = np.linspace(1.10, .72, H)[:, None, None]
    im = Image.fromarray(np.clip(c * y * np.ones((H, W, 1)), 0, 255).astype(np.uint8)); d = ImageDraw.Draw(im)
    u = W / 64
    d.rounded_rectangle([u * .6, u * .6, W - u * .6, H - u * .6], u * 2, outline=(236, 238, 246), width=int(u * .8))
    d.rounded_rectangle([u * 1.5, u * 1.5, W - u * 1.5, H - u * 1.5], u * 1.5, outline=tuple(int(x * .45) for x in color), width=int(u * .35))
    d.rectangle([u * 1.5, u * 12.4, W - u * 1.5, u * 13.0], fill=(236, 238, 246))
    f = font('impact.ttf', int(u * 9.8))
    for dx, col in ((u * .35, (18, 10, 30)), (0, (255, 255, 255))):
        d.text((W / 2 + dx, u * 7.1 + dx), 'SMASH REMIX', col, f, 'mm')
    def window(x0, y0, x1, y1):
        d.rounded_rectangle([x0 - u * .7, y0 - u * .7, x1 + u * .7, y1 + u * .7], u * .9, fill=tuple(int(x * .38) for x in color))
        d.rounded_rectangle([x0, y0, x1, y1], u * .5, fill=(9, 9, 15), outline=(70, 72, 86), width=int(u * .22))
    window(*[u * k for k in (11.4, 14.8, 52.6, 34.0)])
    for x0, t in ((3.4, 'HOME'), (38.6, 'AWAY')):
        g = font('ariblk.ttf', int(u * 5.2))
        d.text((u * (x0 + 11) + u * .3, u * 38.6 + u * .3), t, (18, 10, 30), g, 'mm'); d.text((u * (x0 + 11), u * 38.6), t, (255, 255, 255), g, 'mm')
        window(u * x0, u * 42.4, u * (x0 + 22), u * 61.2)
    # the clock's two dots
    for yy in (21.4, 27.4):
        d.ellipse([u * 31.0, u * (yy - 1), u * 33.0, u * (yy + 1)], fill=(255, 206, 40))
    return out(im, w, h)


SEG = {0: 'abcdef', 1: 'bc', 2: 'abged', 3: 'abgcd', 4: 'fgbc', 5: 'afgcd', 6: 'afgedc', 7: 'abc', 8: 'abcdefg', 9: 'abcdfg', 10: 'g', 11: ''}


def digits(cw=64, ch=96):
    """0 to 9, a dash and an empty one, side by side: lit bars over unlit ones. Grey, for the mesh's or the material's colour."""
    k = 4
    strip = []
    for n in range(12):
        W, H = cw * k, ch * k
        lit, dim = Image.new('L', (W, H)), Image.new('L', (W, H))
        t, m, r = W * .135, W * .13, W * .87
        yt, ym, yb = H * .08, H * .5, H * .92
        def seg(s):
            if s in 'agd':
                y = {'a': yt + t / 2, 'g': ym, 'd': yb - t / 2}[s]; x0, x1 = m + t * .62, r - t * .62
                return [(x0, y), (x0 + t / 2, y - t / 2), (x1 - t / 2, y - t / 2), (x1, y), (x1 - t / 2, y + t / 2), (x0 + t / 2, y + t / 2)]
            x = m + t / 2 if s in 'fe' else r - t / 2
            y0, y1 = (yt + t * .62, ym - t * .10) if s in 'fb' else (ym + t * .10, yb - t * .62)
            return [(x, y0), (x + t / 2, y0 + t / 2), (x + t / 2, y1 - t / 2), (x, y1), (x - t / 2, y1 - t / 2), (x - t / 2, y0 + t / 2)]
        for s in 'abcdefg':
            ImageDraw.Draw(lit if s in SEG[n] else dim).polygon(seg(s), 255)
        slant = (1, .09, -.09 * H / 2, 0, 1, 0)
        lit, dim = lit.transform((W, H), Image.AFFINE, slant, Image.BICUBIC), dim.transform((W, H), Image.AFFINE, slant, Image.BICUBIC)
        halo = np.asarray(lit.filter(ImageFilter.GaussianBlur(W * .055)), float) * .62
        a = np.maximum(np.maximum(np.asarray(lit, float), halo), np.asarray(dim, float) * .085)
        strip.append(np.asarray(Image.fromarray(a.astype(np.uint8)).resize((cw, ch), Image.LANCZOS)))
    a = np.concatenate(strip[:12], 1)
    full = np.zeros((128, 1024), np.uint8); full[:ch, :a.shape[1]] = a
    return full[..., None].repeat(3, -1)


SKIN = [(250, 214, 178), (232, 182, 138), (190, 130, 88), (130, 84, 56), (92, 58, 40)]
HAIR = [(40, 28, 22), (86, 54, 30), (170, 120, 50), (200, 60, 40), (225, 205, 120), (110, 110, 120), (60, 70, 140), (60, 120, 60)]
SHIRT = [(214, 40, 44), (52, 92, 214), (244, 244, 246), (246, 202, 44), (54, 168, 78), (140, 70, 190), (244, 130, 40), (40, 190, 200),
         (238, 110, 160), (70, 74, 90)]


def crowd(seed, w=512, h=64, n=14):
    """A row of people from the chest up, some with their arms or a scarf in the air. Clear between them; it tiles."""
    k = 4
    W, H = w * k, h * k
    im = Image.new('RGBA', (W, H), (0, 0, 0, 0)); d = ImageDraw.Draw(im); r = rng(seed)
    step = W / n
    for i in range(n):
        cx = (i + .5 + r.uniform(-.12, .12)) * step
        base = H * 1.02; head = H * r.uniform(.105, .125); top = H * r.uniform(.40, .50)
        skin, hair, shirt = SKIN[r.integers(5)], HAIR[r.integers(8)], SHIRT[r.integers(10)]
        dark = tuple(int(c * .70) for c in shirt)
        kind = r.integers(6)
        for X in (cx, cx - W, cx + W):
            def limb(p, q, c, t): d.line([p, q], c + (255,), int(t)); d.ellipse([q[0] - t / 2, q[1] - t / 2, q[0] + t / 2, q[1] + t / 2], c + (255,))
            sh = head * 1.75
            y = top + head * 1.9
            if kind in (0, 1, 2):
                for s in (-1, 1) if kind else (1,):
                    e = (X + s * sh * 1.35, y - head * 1.2); hnd = (X + s * sh * 1.05, top - head * 1.35)
                    limb((X + s * sh * .8, y + head * .4), e, shirt, head * .72); limb(e, hnd, skin, head * .55)
                    d.ellipse([hnd[0] - head * .4, hnd[1] - head * .4, hnd[0] + head * .4, hnd[1] + head * .4], skin + (255,))
                if kind == 2:
                    sc = SHIRT[(i * 3 + seed) % 10]
                    d.rectangle([X - sh * 1.25, top - head * 1.9, X + sh * 1.25, top - head * 1.15], sc + (255,))
            d.rounded_rectangle([X - sh, y, X + sh, base + head * 2], head * .9, dark + (255,))
            d.rounded_rectangle([X - sh * .93, y, X + sh * .72, base + head * 2], head * .9, shirt + (255,))
            d.rectangle([X - head * .4, top + head * .7, X + head * .4, y + head * .4], tuple(int(c * .8) for c in skin) + (255,))
            d.ellipse([X - head * 1.04, top - head * 1.16, X + head * 1.04, top + head * .95], hair + (255,))
            d.ellipse([X - head * .84, top - head * .72, X + head * .84, top + head * 1.12], skin + (255,))
            for s in (-1, 1): d.ellipse([X + s * head * .34 - head * .13, top + head * .02, X + s * head * .34 + head * .13, top + head * .36], (30, 22, 26, 255))
            d.ellipse([X - head * .28, top + head * .46, X + head * .28, top + head * .84], (120, 34, 40, 255))
    return np.asarray(im.resize((w, h), Image.LANCZOS))


def ball_sphere(fn, w, h):
    """Around a ball: fn(directions) -> colours. u goes around y, v from the top down."""
    v, u = np.mgrid[0:h * 2, 0:w * 2]
    th, ph = (u + .5) / (w * 2) * 2 * math.pi, (v + .5) / (h * 2) * math.pi
    p = np.stack([np.sin(ph) * np.cos(th), np.cos(ph), np.sin(ph) * np.sin(th)], -1)
    return out(Image.fromarray(np.clip(fn(p), 0, 255).astype(np.uint8)), w, h)


def basketball(w=256, h=128):
    r = rng(4)
    dots = r.normal(size=(2600, 3)); dots /= np.linalg.norm(dots, axis=1, keepdims=True)
    def look(p):
        x, y, z = p[..., 0], p[..., 1], p[..., 2]
        a = np.zeros(p.shape); a[:] = (222, 104, 34)
        a *= (1 + .10 * noise(p.shape[1], p.shape[0], (3, 3), 6))[..., None]
        seam = np.minimum(np.abs(x), np.abs(y))
        curve = np.abs(np.hypot(y, z * 0 + np.sqrt(np.clip(1 - x * x - y * y, 0, 1)) * 0) * 0 + np.abs(x) - (.40 + .42 * y * y))
        line = np.minimum(seam, curve * .85)
        k = np.clip((line - .020) / .014, 0, 1)[..., None]
        edge = np.clip(1 - np.abs(line - .045) / .02, 0, 1)[..., None]
        return a * k + np.array((30, 20, 18)) * (1 - k) - edge * 18
    return ball_sphere(look, w, h)


def soccer_ball(w=256, h=128):
    g = (1 + 5 ** .5) / 2
    ico = np.array([v for a in (-1, 1) for b in (-g, g) for v in ((0, a, b), (a, b, 0), (b, 0, a))], float)
    ico /= np.linalg.norm(ico[0])
    faces = []
    for i in range(12):
        for j in range(i):
            for k in range(j):
                c = ico[i] + ico[j] + ico[k]
                if np.linalg.norm(c) > 2.3: faces.append(c / np.linalg.norm(c))
    c, s = math.cos(.35), math.sin(.35)
    R = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]) @ np.array([[1, 0, 0], [0, c, -s], [0, s, c]])
    pent, hexa = ico @ R.T, np.array(faces) @ R.T
    def look(p):
        a5 = np.arccos(np.clip(p @ pent.T, -1, 1)).min(-1)
        A6 = np.sort(np.arccos(np.clip(p @ hexa.T, -1, 1)), -1)
        out_ = np.zeros(p.shape); out_[:] = (244, 245, 248)
        d5 = a5 / .3480 - A6[..., 0] / .3840                                                  # a pentagon against its hexagons
        k = np.clip(d5 / .05 + .5, 0, 1)[..., None]
        seam = np.minimum(np.abs(d5) * .36, np.where(d5 > 0, A6[..., 1] - A6[..., 0], 9))
        out_ = out_ * k + np.array((32, 32, 40)) * (1 - k)
        q = np.clip((seam - .012) / .022, 0, 1)[..., None]
        return out_ * q + np.array((96, 98, 110)) * (1 - q)
    return ball_sphere(look, w, h)


def barrel(w=256, h=128):
    """Staves with two iron bands; an arrow points out of its mouth. u around, v along."""
    W, H = w * 2, h * 2
    n = 16; r = rng(8)
    x = np.arange(W); k = x * n // W; f = (x * n / W) % 1
    tone = r.normal(0, .07, n)[k] + 1
    edge = np.clip(np.minimum(f, 1 - f) / .09, 0, 1) ** .6
    a = np.zeros((H, W, 3)); a[:] = (176, 104, 52)
    a *= (tone * (.42 + .58 * edge))[None, :, None] * (1 + noise(W, H, (2, 48), 12) * .10)[..., None]
    y = np.arange(H) / H
    for y0, y1 in ((.05, .15), (.30, .37), (.63, .70), (.85, .95)):
        m = (y >= y0) & (y < y1); s = np.sin((y[m] - y0) / (y1 - y0) * math.pi) ** .5
        a[m] = (np.array((70, 72, 84))[None] + s[:, None] * np.array((116, 118, 128)))[:, None]
        for q in range(8):
            c = int((q + .5) * W / 8); a[m, c - 3:c + 3] *= .62
    im = Image.fromarray(np.clip(a, 0, 255).astype(np.uint8)); d = ImageDraw.Draw(im)
    for c in (W * .25, W * .75):
        for grow, col in ((7, (70, 14, 12)), (0, (250, 214, 44))):
            g = grow
            d.polygon([(c - 15 - g, H * .20 - g), (c + 15 + g, H * .20 - g), (c + 15 + g, H * .52 - g * .4), (c + 36 + g * 1.9, H * .52 - g * .4),
                       (c, H * .82 + g * 1.5), (c - 36 - g * 1.9, H * .52 - g * .4), (c - 15 - g, H * .52 - g * .4)], fill=col)
    return out(im, w, h)


def dome(w=64, h=256):
    """The dark behind the stands, with the lamps of the roof far off."""
    y = np.linspace(0, 1, h)[:, None]
    a = (np.array((7, 8, 20)) * (1 - y) + np.array((26, 30, 72)) * y)[:, None].repeat(w, 1)
    return np.clip(a, 0, 255).astype(np.uint8)


def flood(w=64, h=64):
    y, x = np.mgrid[0:h, 0:w]; r = np.hypot(x - w / 2 + .5, y - h / 2 + .5) / (w / 2)
    k = np.clip(np.exp(-(r / .22) ** 2) + .45 * np.clip(1 - r, 0, 1) ** 2, 0, 1) * 255
    return np.stack([np.full_like(k, 255)] * 3 + [k], -1).astype(np.uint8)
