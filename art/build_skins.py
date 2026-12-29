"""Builds the overlay skins from art/base.png (controller artwork, 1280x847, transparent; see art/README.md).
Usage: python build_skins.py <output skins folder>
Every layer shares one 1280x960 canvas, so a custom skin only has to keep the same layout."""
import sys, os
import numpy as np, cv2
from PIL import Image, ImageDraw, ImageFont, ImageFilter

HERE = os.path.dirname(os.path.abspath(__file__))
W, H, TOP = 1280, 960, 113
SS = 4
base = np.zeros((H, W, 4), np.float32)
base[TOP:, :] = np.asarray(Image.open(os.path.join(HERE, "base.png")).convert("RGBA"), np.float32)
rgb, alpha = base[..., :3].copy(), base[..., 3].copy()
# plain home button instead of the brand logo
_m = np.zeros((H, W), np.uint8); _m[369 + TOP:447 + TOP, 590:688] = 255
rgb = cv2.inpaint(rgb.astype(np.uint8), _m, 5, cv2.INPAINT_TELEA).astype(np.float32)
lum = rgb @ np.array([.299, .587, .114], np.float32) / 255
yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)

STICKS = [(435, 418 + TOP), (844, 418 + TOP)]
FACE = {"triangle": (1042, 149 + TOP), "square": (949, 243 + TOP), "circle": (1135, 243 + TOP), "cross": (1042, 336 + TOP)}
LINE = np.array([88, 95, 110], np.float32)

def ss(a, b, v): t = np.clip((v - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def disc(cx, cy, r): return np.clip(r + .5 - np.hypot(xx - cx, yy - cy), 0, 1)
def soft(m): return cv2.GaussianBlur(m.astype(np.float32), (0, 0), .8)

def outlined(seed, box):
    """Mask of a button given a point inside it: the area enclosed by its outline, plus the outline."""
    x0, y0, x1, y1 = box
    region = np.zeros((H, W), np.uint8)
    line = (lum < .70).astype(np.uint8)
    walls = np.ones((H + 2, W + 2), np.uint8); walls[1 + y0:1 + y1, 1 + x0:1 + x1] = line[y0:y1, x0:x1]
    cv2.floodFill(region, walls, seed, 1)
    cnt, _ = cv2.findContours(region, cv2.RETR_EXTERNAL, cv2.CHAIN_APPROX_NONE)
    region[:] = 0; cv2.drawContours(region, cnt, -1, 1, -1)       # closes the arrow
    return region

def polyfill(pts):
    im = Image.new("L", (W * SS, H * SS)); ImageDraw.Draw(im).polygon([(x * SS, y * SS) for x, y in pts], fill=255)
    return np.asarray(im.resize((W, H), Image.LANCZOS), np.float32) / 255

def bezier(p0, p1, p2, p3, n=40):
    t = np.linspace(0, 1, n)[:, None]; p0, p1, p2, p3 = map(np.array, (p0, p1, p2, p3))
    return list(map(tuple, (1-t)**3*p0 + 3*(1-t)**2*t*p1 + 3*(1-t)*t*t*p2 + t**3*p3))

# ---- button masks
glyph = np.zeros((H, W), np.float32); masks = {}
for n, (cx, cy) in FACE.items():
    masks[n] = disc(cx, cy, 42)
    glyph = np.maximum(glyph, disc(cx, cy, 34.5) * ss(.80, .69, lum))
D = {"up": (241, 200, (195, 128, 288, 236)), "down": (241, 290, (195, 250, 288, 360)),
     "left": (185, 243, (125, 195, 236, 290)), "right": (297, 243, (250, 195, 360, 290))}
arrow = np.zeros_like(glyph)
for n, (sx, sy, b) in D.items():
    inner = outlined((sx, sy + TOP), (b[0], b[1] + TOP, b[2], b[3] + TOP))
    masks[n] = soft(cv2.dilate(inner, np.ones((3, 3), np.uint8), iterations=5))
    core = cv2.erode(inner, np.ones((3, 3), np.uint8), iterations=4)
    arrow = np.maximum(arrow, core * ss(.78, .55, lum))
for n, s, b in (("create", (341, 102), (318, 66, 364, 138)), ("options", (939, 102), (916, 66, 962, 138))):
    inner = outlined((s[0], s[1] + TOP), (b[0], b[1] + TOP, b[2], b[3] + TOP))
    masks[n] = soft(cv2.dilate(inner, np.ones((3, 3), np.uint8), iterations=2))
dark = (lum < .35) & (alpha > 0)
for n, (a, b) in (("l1", (150, 332)), ("r1", (948, 1130))):
    m = np.zeros((H, W), np.uint8); m[TOP:TOP + 62, a:b] = dark[TOP:TOP + 62, a:b]
    masks[n] = soft(m) * (alpha / 255)
pad = polyfill([(386, TOP - 5), (386, 40 + TOP), (416, 230 + TOP), (440, 270 + TOP), (480, 288 + TOP), (800, 288 + TOP),
                (840, 270 + TOP), (864, 230 + TOP), (895, 40 + TOP), (895, TOP - 5)])
masks["touchpad"] = soft(pad * ss(.70, .78, lum)) * (alpha / 255)
masks["ps"] = disc(640, 408 + TOP, 23)

# ---- idle body: clearer glyphs, empty stick wells, bumper edge
def mix(img, m, col): return img * (1 - m[..., None]) + np.asarray(col, np.float32) * m[..., None]
body = mix(rgb, glyph * .85, LINE); body = mix(body, arrow * .8, LINE)
for cx, cy in STICKS:
    d = np.hypot(xx - cx, yy - cy)
    well = np.array([9, 11, 16], np.float32) + (np.clip(d / 84, 0, 1) ** 3)[..., None] * np.array([14, 17, 24], np.float32)
    m = disc(cx, cy, 84)[..., None]; body = body * (1 - m) + well * m
    body = mix(body, np.clip(1.6 - np.abs(d - 84), 0, 1) * .5, (84, 92, 110))
d = np.hypot(xx - 640, yy - 408 - TOP); body = mix(body, disc(640, 408 + TOP, 23) * .5, (12, 15, 22)); body = mix(body, np.clip(1.8 - np.abs(d - 23), 0, 1) * .7, (84, 92, 110))
for n in ("l1", "r1"):
    m = masks[n]; edge = np.clip(m - np.roll(m, 5, 0), 0, 1); body = mix(body, edge * .55, (150, 158, 176))

def to_black(img):
    l = img @ np.array([.299, .587, .114], np.float32) / 255
    blue = np.clip((img[..., 2] - img[..., 0]) / 255 * 2.2 - .45, 0, 1)
    t = ss(.30, .80, l); shell = .185 + (l - .83) * .3
    v = (l * .55 + .015) * (1 - t) + shell * t
    zone = np.zeros((H, W), np.float32)
    for n in list(FACE) + list(D): zone = np.maximum(zone, masks[n])
    icon = np.zeros((H, W), np.uint8); icon[46 + TOP:140 + TOP, 316:368] = 1; icon[46 + TOP:140 + TOP, 912:966] = 1
    zone = np.maximum(cv2.GaussianBlur(cv2.dilate(zone, np.ones((5, 5))), (0, 0), .7), cv2.GaussianBlur(icon.astype(np.float32), (0, 0), 3)).clip(0, 1)
    v = v * (1 - zone) + np.clip(.185 + (.83 - l) * 1.05, .15, .62) * zone
    out = v[..., None] * np.array([245, 250, 268], np.float32)
    return out * (1 - blue[..., None]) + img * blue[..., None]

# ---- triggers (drawn here, the artwork has none)
def trigger(mirror, fill_top, fill_bot, edge, text, label):
    p = bezier((166, 178), (172, 100), (196, 30), (252, 14)) + bezier((252, 14), (276, 7), (300, 12), (312, 30)) + \
        bezier((312, 30), (324, 60), (325, 120), (326, 178))
    if mirror: p = [(W - x, y) for x, y in p]
    im = Image.new("RGBA", (W * SS, 200 * SS)); g = np.zeros((200 * SS, W * SS, 4), np.uint8)
    t = np.linspace(0, 1, 200 * SS)[:, None]
    g[..., :3] = (np.array(fill_top) * (1 - t) + np.array(fill_bot) * t)[:, None, :]; g[..., 3] = 255
    m = Image.new("L", im.size); ImageDraw.Draw(m).polygon([(x * SS, y * SS) for x, y in p], fill=255)
    im.paste(Image.fromarray(g), (0, 0), m)
    dr = ImageDraw.Draw(im); dr.line([(x * SS, y * SS) for x, y in p], fill=edge, width=4 * SS, joint="curve")
    f = ImageFont.truetype("/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf", 44 * SS)
    cx = 262 if not mirror else W - 262
    dr.text((cx * SS, 66 * SS), label, font=f, fill=text, anchor="mm")
    out = Image.new("RGBA", (W, H)); out.paste(im.resize((W, 200), Image.LANCZOS), (0, 0)); return np.asarray(out, np.float32)

def stick(rim, outer, inner, core):
    S = 200; n = S * SS; y, x = np.mgrid[0:n, 0:n].astype(np.float32); c = (n - 1) / 2
    d = np.hypot(x - c, y - c) / SS; out = np.zeros((n, n, 4), np.float32); v = ((y - c) / SS / 78)[..., None]
    shadow = np.clip(1 - np.maximum(d - 74, 0) / 20, 0, 1) * 110 * (d < 96); out[..., 3] = shadow
    def put(r, col, shade=0.0):
        m = np.clip((r - d) * SS + .5, 0, 1)[..., None]; col = np.clip(np.array(col, np.float32) * (1 + shade * v), 0, 255)
        out[..., :3] = out[..., :3] * (1 - m) + col * m; out[..., 3:] = np.maximum(out[..., 3:], m * 255)
    put(78, rim); put(72.5, outer, -.35); put(53, inner, 0); put(49, core, .55)
    return np.asarray(Image.fromarray(np.clip(out, 0, 255).astype(np.uint8)).resize((S, S), Image.LANCZOS))

def save(path, img, a=None):
    if a is not None: img = np.dstack([img, a])
    Image.fromarray(np.clip(img + .5, 0, 255).astype(np.uint8)).save(path, optimize=True)

def pressed_layer(fill, ink):
    img = np.zeros((H, W, 3), np.float32) + np.array(fill, np.float32); a = np.zeros((H, W), np.float32)
    img = mix(img, np.clip(np.maximum(glyph, arrow) * 1.4, 0, 1), ink)
    for n in list(FACE) + list(D) + ["create", "options"]: a = np.maximum(a, masks[n])
    for n in ("l1", "r1", "ps"):                       # dark parts light up
        img = mix(img, (masks[n] > .001).astype(np.float32), (238, 242, 250)); a = np.maximum(a, masks[n])
    m = (masks["touchpad"] > .001) & (a < .01); img[m] = fill
    return img, np.where(m, masks["touchpad"] * .45, a) * 255

for name in ("white", "black"):
    out = os.path.join(sys.argv[1], name); os.makedirs(out, exist_ok=True); blk = name == "black"
    save(out + "/body.png", to_black(body) if blk else body, alpha)
    fill, ink = ((240, 243, 250), (20, 23, 32)) if blk else ((22, 27, 42), (255, 255, 255))
    save(out + "/pressed.png", *pressed_layer(fill, ink))
    idle = trigger(0, (58, 62, 76), (22, 24, 32), (128, 136, 156, 255), (176, 184, 202, 255), "L2")
    idle += trigger(1, (58, 62, 76), (22, 24, 32), (128, 136, 156, 255), (176, 184, 202, 255), "R2"); save(out + "/triggers.png", idle)
    lit = trigger(0, (250, 252, 255), (214, 221, 234), (255, 255, 255, 255), (22, 27, 42, 255), "L2")
    lit += trigger(1, (250, 252, 255), (214, 221, 234), (255, 255, 255, 255), (22, 27, 42, 255), "R2"); save(out + "/triggers_pressed.png", lit)
    Image.fromarray(stick((140, 149, 170), (52, 57, 70), (30, 33, 42), (42, 46, 57))).save(out + "/stick.png")
    Image.fromarray(stick((255, 255, 255), (222, 228, 240), (120, 128, 148), (236, 240, 248))).save(out + "/stick_pressed.png")
