"""Thornhollow launcher art, drawn from scratch: res/launcher_bg.png (dark backdrop) and res/logo.png (the emblem)."""
import os, re, sys, tempfile
import numpy as np
from PIL import Image
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
res = os.path.join(root, "port", "src", "pc", "res")
W, H = 2560, 1440
y, x = np.mgrid[0:H, 0:W].astype(np.float32)
u, v = x / W, y / H
c = np.array([7, 13, 19], np.float32) * (1 - v)[..., None] + np.array([4, 8, 12], np.float32) * v[..., None]
d = np.sqrt(((u - 0.735) * W / H) ** 2 + (v - 0.47) ** 2)
c += np.exp(-(d / 0.46) ** 2)[..., None] * np.array([10, 58, 62], np.float32)
c += np.exp(-(np.sqrt(((u - 0.735) * W / H / 1.7) ** 2 + ((v - 1.08) / 0.5) ** 2) / 0.62) ** 2)[..., None] * np.array([34, 22, 6], np.float32)
c += np.random.default_rng(3).uniform(-0.8, 0.8, (H, W, 1)).astype(np.float32)   # breaks up banding
Image.fromarray(np.clip(c, 0, 255).astype(np.uint8), "RGB").save(os.path.join(res, "launcher_bg.png"), compress_level=9)
src = open(os.path.join(root, "tools", "pc_icons.py"), encoding="utf-8").read().split("\nicons = [")[0].replace("S = 1024 ", "S = 1536 ")
sys.argv = ["x", tempfile.mkdtemp()]
g = {}
exec(compile(src, "pc_icons", "exec"), g)
g["design_c"]().save(os.path.join(res, "logo.png"), compress_level=9)
