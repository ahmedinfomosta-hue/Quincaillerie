import math, struct
import numpy as np
from PIL import Image, ImageDraw
SS = 4

def canvas(sz):
    S = sz * SS
    im = Image.new("RGBA", (S, S), (0, 0, 0, 0))
    return im, ImageDraw.Draw(im), S / 100.0

def fin(im, sz): return im.resize((sz, sz), Image.LANCZOS)
def pts(k, l): return [(x * k, y * k) for x, y in l]
def line(d, k, l, w, col, caps=True):
    d.line(pts(k, l), fill=col, width=int(w * k), joint="curve")
    if caps:
        r = w * k / 2
        for x, y in (l[0], l[-1]): d.ellipse((x*k-r, y*k-r, x*k+r, y*k+r), fill=col)
def circ(d, k, cx, cy, r, fill=None, outline=None, width=0):
    d.ellipse(((cx-r)*k, (cy-r)*k, (cx+r)*k, (cy+r)*k), fill=fill, outline=outline, width=int(width*k))
def rr(d, k, x0, y0, x1, y1, r, fill):
    d.rounded_rectangle((x0*k, y0*k, x1*k, y1*k), radius=r*k, fill=fill)

W = (255, 255, 255, 255)
def dash(sz=64):
    im, d, k = canvas(sz)
    rr(d, k, 8, 8, 46, 56, 6, W); rr(d, k, 54, 8, 92, 36, 6, W)
    rr(d, k, 8, 64, 46, 92, 6, W); rr(d, k, 54, 44, 92, 92, 6, W)
    return fin(im, sz)
def prod(sz=64):
    im, d, k = canvas(sz)
    d.polygon(pts(k, [(50, 8), (90, 28), (50, 48), (10, 28)]), fill=W)
    d.polygon(pts(k, [(10, 36), (46, 55), (46, 94), (10, 75)]), fill=(255, 255, 255, 210))
    d.polygon(pts(k, [(54, 55), (90, 36), (90, 75), (54, 94)]), fill=(255, 255, 255, 150))
    return fin(im, sz)
def cat(sz=64):
    im, d, k = canvas(sz)
    for i, a in enumerate((255, 200, 150)):
        y = 12 + i * 22
        d.polygon(pts(k, [(50, y), (92, y + 18), (50, y + 36), (8, y + 18)]), fill=(255, 255, 255, a))
    return fin(im, sz)
def four(sz=64):
    im, d, k = canvas(sz)
    rr(d, k, 4, 22, 58, 68, 4, W)
    d.polygon(pts(k, [(62, 36), (80, 36), (96, 54), (96, 68), (62, 68)]), fill=W)
    circ(d, k, 24, 74, 11, fill=(27, 38, 59, 255)); circ(d, k, 24, 74, 7, fill=W)
    circ(d, k, 76, 74, 11, fill=(27, 38, 59, 255)); circ(d, k, 76, 74, 7, fill=W)
    return fin(im, sz)
def vente(sz=64):
    im, d, k = canvas(sz)
    line(d, k, [(4, 14), (18, 14), (30, 64), (80, 64)], 7, W)
    d.polygon(pts(k, [(22, 28), (94, 28), (84, 54), (30, 54)]), fill=W)
    circ(d, k, 38, 82, 8, fill=W); circ(d, k, 72, 82, 8, fill=W)
    return fin(im, sz)
def achat(sz=64):
    im, d, k = canvas(sz)
    line(d, k, [(8, 58), (8, 90), (92, 90), (92, 58)], 8, W)
    line(d, k, [(50, 8), (50, 62)], 9, W)
    d.polygon(pts(k, [(26, 44), (74, 44), (50, 74)]), fill=W)
    return fin(im, sz)
def quit_(sz=64):
    im, d, k = canvas(sz)
    d.polygon(pts(k, [(10, 12), (50, 6), (50, 94), (10, 88)]), fill=W)
    line(d, k, [(54, 50), (82, 50)], 9, W)
    d.polygon(pts(k, [(74, 32), (96, 50), (74, 68)]), fill=W)
    return fin(im, sz)
def logo(sz=128):
    im, d, k = canvas(sz)
    O = (240, 140, 40, 255); G = (225, 232, 245, 255)
    # marteau
    line(d, k, [(24, 80), (66, 38)], 10, (200, 150, 90, 255))
    d.polygon(pts(k, [(52, 16), (86, 12), (92, 40), (70, 46), (56, 36)]), fill=G)
    # cle plate
    line(d, k, [(78, 82), (36, 40)], 10, O)
    circ(d, k, 30, 34, 16, fill=O); circ(d, k, 30, 34, 8, fill=(0, 0, 0, 0))
    d.polygon(pts(k, [(22, 22), (30, 34), (14, 34)]), fill=(0, 0, 0, 0))
    return fin(im, sz)

def save_bin(name, img):
    a = np.array(img.convert("RGBA"), dtype=np.float32)
    al = a[..., 3:4] / 255.0
    out = np.zeros_like(a)
    out[..., 0] = a[..., 2] * al[..., 0]; out[..., 1] = a[..., 1] * al[..., 0]; out[..., 2] = a[..., 0] * al[..., 0]
    out[..., 3] = a[..., 3]
    out = np.clip(out + 0.5, 0, 255).astype(np.uint8)
    h, w = out.shape[:2]
    with open("res/" + name + ".bin", "wb") as f:
        f.write(struct.pack("<II", w, h)); f.write(out.tobytes())

names = ["logo", "dash", "prod", "cat", "four", "vente", "achat", "quit"]
imgs = {"logo": logo(), "dash": dash(), "prod": prod(), "cat": cat(), "four": four(),
        "vente": vente(), "achat": achat(), "quit": quit_()}
for n in names: save_bin(n, imgs[n])
sheet = Image.new("RGBA", (800, 140), (27, 38, 59, 255)); x = 0
for n in names:
    im = imgs[n]; sheet.alpha_composite(im, (x, 6)); x += im.width + 10
sheet.convert("RGB").save("res/preview.png")
ic = Image.new("RGBA", (256, 256), (0, 0, 0, 0))
ImageDraw.Draw(ic).rounded_rectangle((8, 8, 248, 248), radius=48, fill=(27, 38, 59, 255))
ic.alpha_composite(imgs["logo"].resize((200, 200), Image.LANCZOS), (28, 28))
ic.save("app.ico", sizes=[(16,16),(24,24),(32,32),(48,48),(64,64),(256,256)])
out = ["/* genere automatiquement - images BGRA pre-multipliees */"]
for i, n in enumerate(names):
    data = open(f"res/{n}.bin", "rb").read()
    out.append(f"static const unsigned char d{i}[] __attribute__((aligned(4))) = {{")
    for j in range(0, len(data), 24): out.append(",".join(str(b) for b in data[j:j+24]) + ",")
    out.append("};")
out.append("const unsigned char *const g_imgdata[] = {" + ",".join(f"d{i}" for i in range(len(names))) + "};")
open("res_data.c", "w").write("\n".join(out))
print("ok")
