"""Generates a crisp multi-resolution retro 1997 filing-cabinet icon for SmartCenter.exe."""
from pathlib import Path
from PIL import Image, ImageDraw

def draw_cabinet_icon(size: int) -> Image.Image:
    img = Image.new("RGBA", (size, size), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    s = size / 32.0

    def r(x0, y0, x1, y1):
        return [round(x0 * s), round(y0 * s), round(x1 * s), round(y1 * s)]

    # Outer classic metal filing cabinet body with drop shadow
    d.rectangle(r(4, 3, 29, 30), fill=(30, 36, 46, 200))
    d.rectangle(r(3, 2, 28, 29), fill=(110, 128, 152, 255), outline=(28, 36, 48, 255), width=max(1, round(s)))
    # Top highlight bevel
    d.line([round(4*s), round(3*s), round(27*s), round(3*s)], fill=(210, 224, 240, 255), width=max(1, round(s)))
    d.line([round(4*s), round(3*s), round(4*s), round(28*s)], fill=(185, 202, 224, 255), width=max(1, round(s)))

    # Three tactile filing drawers (top open slightly revealing colorful hanging folder tabs!)
    # Drawer 1 (top, slightly pulled open with teal & yellow folder tabs peeking!)
    d.rectangle(r(6, 5, 25, 11), fill=(0, 123, 123, 255), outline=(24, 48, 52, 255), width=max(1, round(0.8*s)))
    d.rectangle(r(13, 4, 23, 8), fill=(255, 244, 150, 255), outline=(60, 52, 24, 255), width=max(1, round(0.8*s)))
    d.rectangle(r(5, 7, 26, 13), fill=(104, 126, 156, 255), outline=(32, 42, 58, 255), width=max(1, round(0.8*s)))
    # Gold/chrome pull handle
    d.rectangle(r(12, 9, 19, 11), fill=(242, 210, 108, 255), outline=(58, 42, 16, 255), width=max(1, round(0.6*s)))

    # Drawer 2 (middle)
    d.rectangle(r(5, 14, 26, 20), fill=(88, 108, 138, 255), outline=(32, 42, 58, 255), width=max(1, round(0.8*s)))
    d.rectangle(r(12, 16, 19, 18), fill=(235, 242, 250, 255), outline=(44, 52, 66, 255), width=max(1, round(0.6*s)))

    # Drawer 3 (bottom)
    d.rectangle(r(5, 21, 26, 27), fill=(76, 94, 122, 255), outline=(32, 42, 58, 255), width=max(1, round(0.8*s)))
    d.rectangle(r(12, 23, 19, 25), fill=(235, 242, 250, 255), outline=(44, 52, 66, 255), width=max(1, round(0.6*s)))

    return img

def main():
    out = Path(__file__).resolve().parent.parent / "resources" / "SmartCenter.ico"
    base = draw_cabinet_icon(256)
    imgs = [draw_cabinet_icon(sz) for sz in (16, 24, 32, 48, 64, 128, 256)]
    base.save(out, format="ICO", sizes=[(im.width, im.height) for im in imgs], append_images=imgs[:-1])
    print(f"Generated {out} ({out.stat().st_size} bytes)")

if __name__ == "__main__":
    main()
