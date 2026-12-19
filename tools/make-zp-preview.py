# 4.21.27: ภาพ z1-z9 ตอนนี้ทำจาก ZanGrade.fx ตัวจริงรันใน WebGL ไม่ใช่สคริปต์นี้ (สูตรในนี้เป็นของรุ่นก่อน 4.21.27)
# ภาพตัวอย่างพรีเซ็ต Zan (site/zp/<key>-0.jpg กลางวัน, -1.jpg กลางคืน) จำลองสูตรสีของ ZanGrade.fx บนภาพเดิม site/zp/orig-*.jpg
# ใช้: python3 tools/make-zp-preview.py z6 z7 z8   (อ่านค่าพรีเซ็ตจาก ZL ใน recovered/ui.html)
# เป็นการจำลอง ไม่ใช่ภาพจากเกมจริง: ส่วนที่ใช้ความลึก/ฟ้าจริงของเกม (HorizonDehaze, Atmosphere, Mist ตามระยะ) ทำแบบประมาณ
import base64, json, re, sys
import numpy as np
from PIL import Image, ImageFilter

ROOT = __file__.rsplit('/tools/', 1)[0]
LW = np.array([0.2126, 0.7152, 0.0722])


def zl():
    s = open(ROOT + '/recovered/ui.html', encoding='utf-8').read()
    b = base64.b64decode(re.search(r"const ZL = .*?atob\('([^']+)'\)", s).group(1))
    k = [90, 97, 110, 7, 76, 111, 111, 107, 19]
    return json.loads(bytes(c ^ k[i % len(k)] for i, c in enumerate(b)).decode('utf-8'))


def sstep(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def shoulder(x):
    S = .8
    return np.where(x >= S, S + (1 - S) * (1 - np.exp(-(x - S) / (1 - S))), x)


def lum(c):
    return c @ LW


def blur(c, r):
    im = Image.fromarray((np.clip(c, 0, 1) * 255).astype(np.uint8))
    return np.asarray(im.filter(ImageFilter.GaussianBlur(r))).astype(float) / 255


def hue_sat(c):
    mx, mn = c.max(-1), c.min(-1)
    d = mx - mn + 1e-6
    r, g, b = c[..., 0], c[..., 1], c[..., 2]
    h = np.where(mx == r, ((g - b) / d) % 6, np.where(mx == g, (b - r) / d + 2, (r - g) / d + 4)) / 6
    hl = (mx + mn) / 2
    return h, np.clip(d / (1 - np.abs(2 * hl - 1) + 1e-6), 0, 1)


def grade(src, p):
    g = lambda k, d=0.0: p.get(k, d)
    c = src.copy()
    H, W = c.shape[:2]
    uvy = (np.arange(H)[:, None] + .5) / H * np.ones((1, W))
    uvx = (np.arange(W)[None, :] + .5) / W * np.ones((H, 1))
    avgL = lum(c).mean()
    night = (1 - sstep(.12, .3, avgL)) * g('NightAuto', .7)
    blk = g('Black') * (1 - .6 * night)
    c = shoulder(np.clip((c - blk) / (1 - blk), 0, 1) * 2 ** g('Exposure') * (1 + .12 * night))
    if night > 0:
        c = np.clip(c, 0, 1) ** (1 / (1 + .28 * night))
        c = np.clip((c - .02 * night) / (1 - .02 * night), 0, 1)
    F = g('Filmic')
    if F > 0:
        L0 = lum(c)[..., None]
        e = 1 + .35 * F
        Lt = np.maximum(L0, 0) ** e / .5 ** e * .5
        c = np.where(L0 > .02, c * (Lt / np.maximum(L0, 1e-4)), c + (Lt - L0))
        c = shoulder(c)
        Lt = lum(c)[..., None]
        c = np.clip(c + (Lt - c) * F * .5 * sstep(.7, 1, Lt), 0, 1)
    L = lum(c)[..., None]
    Lb = lum(blur(c, max(2, W / 96)))[..., None]
    clar = g('Clarity') * (1 - .4 * night)
    c = np.clip(c + (L - Lb) * clar * np.clip(4 * L * (1 - L), 0, 1), 0, 1)
    hd = g('HorizonDehaze')
    if hd > 0:  # ขอบฟ้าประมาณที่ 0.42 ของภาพ
        hb = np.exp(-((uvy - .42) / .14) ** 2)[..., None] * .7
        c = np.clip(c + ((Lb + (c - Lb) * 1.8 - .03) - c) * hb * hd * .6, 0, 1)
    c = np.clip(c + (c * c * (3 - 2 * c) - c) * g('Contrast'), 0, 1)
    h, s = hue_sat(c)
    L = lum(c)[..., None]
    top = (1 - sstep(.3, .6, uvy))
    bluish = sstep(.5, .55, h) * (1 - sstep(.7, .76, h)) * sstep(.1, .2, s)
    sk = (bluish * top)[..., None]
    c = L + (c - L) * (1 + g('SkyDeep') * sk)
    c = c * (1 - .18 * g('SkyDeep') * sk)
    skym = (top * sstep(.45, .65, L[..., 0]) * np.maximum(bluish, 1 - sstep(.08, .18, s)))[..., None]
    c = c + np.clip(L - Lb, -.06, .06) * g('SkyClouds') * 1.5 * skym
    lTint = min(1, g('LightTint') + .25 * night)
    if lTint > 0:
        LC = np.array(g('LightColor', [1, .8, .6]))
        light = (sstep(.55, .85, L) * sstep(.05, .18, L - Lb) * (1 - sstep(.5, .75, Lb)))
        c = c + (LC * c.max(-1, keepdims=True) - c) * light * lTint
    nb = g('NeonBoost')
    if nb > 0:
        neon = (sstep(.4, .7, s) * sstep(.35, .7, L[..., 0]) * (1 - sstep(.2, .4, Lb[..., 0])) * (.4 + .6 * night))[..., None]
        c = (L + (c - L) * (1 + nb * neon)) * (1 + .3 * nb * neon)
    c = np.clip(c, 0, 1)
    h, s = hue_sat(c)
    wat = (sstep(.44, .47, h) * (1 - sstep(.56, .6, h)) * sstep(.15, .25, s) * (1 - top * .5))[..., None]
    L = lum(c)[..., None]
    c = np.clip(L + (c - L) * (1 + g('WaterSat') * wat), 0, 1)
    mx, mn = c.max(-1, keepdims=True), c.min(-1, keepdims=True)
    h, s = hue_sat(c)
    hh = np.where(h > .5, h - 1, h)
    L = lum(c)[..., None]
    skin = (sstep(-.04, 0, hh) * (1 - sstep(.09, .13, hh)) * sstep(.12, .25, s) * (1 - sstep(.65, .85, s)))[..., None] * sstep(.15, .3, L)
    f = 1 + g('Saturation') + g('Vibrance') * (1 - (mx - mn))
    f = 1 + (f - 1) * (1 - skin * g('SkinProtect'))
    c = np.clip(L + (c - L) * f, 0, 1) * (1 + g('SkinLift') * skin)
    L = lum(c)[..., None]
    c2 = c + (np.array(g('ShadowTint', [0, 0, 0])) * (1 - L) ** 2 + np.array(g('HighTint', [0, 0, 0])) * L * L) * g('SplitAmt')
    c = c2 + (L - lum(c2)[..., None])
    L = lum(c)[..., None]
    T, Ti = g('Temp'), g('Tint')
    c = c * np.array([1 + T * .1 + Ti * .03, 1 + T * .01 - Ti * .06, 1 - T * .1 + Ti * .03])
    c = np.clip(c + (L - lum(c)[..., None]), 0, 1)
    v = np.sqrt(((uvx * 2 - 1)) ** 2 + ((uvy * 2 - 1) * .75) ** 2)
    c = c * (1 - sstep(.55, 1.35, v) * g('Vignette') * (1 - .4 * night))[..., None]
    sh = g('Sharp')
    if sh > 0:
        c = np.clip(c + (c - blur(c, .8)) * sh * 1.2, 0, 1)
    return np.clip(c, 0, 1)


if __name__ == '__main__':
    P = zl()
    for key in sys.argv[1:]:
        for i in (0, 1):
            src = np.asarray(Image.open(f'{ROOT}/site/zp/orig-{i}.jpg').convert('RGB')).astype(float) / 255
            out = grade(src, P[key])
            Image.fromarray((out * 255 + .5).astype(np.uint8)).save(f'{ROOT}/site/zp/{key}-{i}.jpg', quality=90)
            print('wrote', f'site/zp/{key}-{i}.jpg')
