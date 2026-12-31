"""Makes the PC launcher's art (assets/ next to the exe) from port/src/pc/res.
PNG, 8-bit, not interlaced: that is all the launcher's small PNG reader handles."""
import sys, os, shutil
from PIL import Image
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
dest = sys.argv[1] if len(sys.argv) > 1 else os.path.join(root, "build", "windows-x64", "assets")
os.makedirs(dest, exist_ok=True)
own = os.path.join(root, "port", "src", "pc", "res")  # drawn by tools/pc_launcher_art.py and tools/pc_icons.py
for f in ("launcher_bg.png", "logo.png"):
    shutil.copyfile(os.path.join(own, f), os.path.join(dest, f))
icon = Image.open(os.path.join(root, "port", "src", "pc", "res", "icon.png")).convert("RGBA").resize((256, 256), Image.LANCZOS)
icon.save(os.path.join(dest, "icon.png"))
icon.save(os.path.join(dest, "icon.ico"), sizes=[(16, 16), (24, 24), (32, 32), (48, 48), (64, 64), (128, 128), (256, 256)])
print("assets ->", dest, [(f, os.path.getsize(os.path.join(dest, f))) for f in os.listdir(dest)])
