"""render.py - turn the simulator's frames into OLED-looking PNG stills and an animated GIF.

    python3 render.py <frames folder> <output folder>

Needs Pillow.  Reads index.tsv written by the simulator: file, show time (ms), still name, caption.
"""
import re
import sys
from pathlib import Path

from PIL import Image, ImageDraw

SCALE = 3
BEZEL = 10
RADIUS = 10
OFF = (11, 15, 20)          # Unlit OLED
LIT = (226, 236, 255)       # Lit pixel
EDGE = (160, 176, 200)      # Right/bottom edge of a lit pixel: a faint pixel grid
FRAME = (28, 33, 43)        # Bezel
TEXT = (150, 162, 180)      # Caption text (GIF only)
CAPTION_H = 26

HERE = Path(__file__).resolve().parent
FONT = [int(h, 16) for h in re.findall(r"0x([0-9A-Fa-f]{2})", (HERE / "sim" / "glcdfont.h").read_text())]


def load_pgm(path):
    data = path.read_bytes()
    parts = data.split(b"\n", 3)          # P5 / "w h" / 255 / pixels
    w, h = map(int, parts[1].split())
    return w, h, parts[3][: w * h]


def screen(path):
    """The 128x64 frame, scaled up, with the faint pixel grid."""
    w, h, px = load_pgm(path)
    img = Image.new("RGB", (w * SCALE, h * SCALE), OFF)
    d = ImageDraw.Draw(img)
    for y in range(h):
        for x in range(w):
            if px[y * w + x]:
                x0, y0 = x * SCALE, y * SCALE
                d.rectangle([x0, y0, x0 + SCALE - 1, y0 + SCALE - 1], fill=EDGE)
                d.rectangle([x0, y0, x0 + SCALE - 2, y0 + SCALE - 2], fill=LIT)
    return img


def draw_text(d, x, y, text, size, colour):
    """The same 5x7 font as the panel, for captions."""
    for ch in text:
        c = ord(ch) if ord(ch) < 176 else ord(ch) + 1
        for i in range(5):
            line = FONT[c * 5 + i]
            for j in range(8):
                if line >> j & 1:
                    d.rectangle([x + i * size, y + j * size, x + i * size + size - 1, y + j * size + size - 1], fill=colour)
        x += 6 * size


def still(scr):
    """PNG: the screen in a rounded bezel, transparent outside."""
    w, h = scr.width + 2 * BEZEL, scr.height + 2 * BEZEL
    img = Image.new("RGBA", (w, h), (0, 0, 0, 0))
    ImageDraw.Draw(img).rounded_rectangle([0, 0, w - 1, h - 1], RADIUS, fill=FRAME + (255,))
    img.paste(scr, (BEZEL, BEZEL))
    return img


def gif_frame(scr, caption):
    """GIF: the screen in its bezel with a caption underneath, all opaque."""
    w, h = scr.width + 2 * BEZEL, scr.height + 2 * BEZEL + CAPTION_H
    img = Image.new("RGB", (w, h), FRAME)
    img.paste(scr, (BEZEL, BEZEL))
    d = ImageDraw.Draw(img)
    room = (w - 2 * BEZEL) // 12
    if len(caption) > room:
        print(f"warning: caption cut to {room} characters: {caption!r}")
        caption = caption[:room]
    draw_text(d, (w - len(caption) * 12) // 2, scr.height + BEZEL + 6, caption, 2, TEXT)
    return img


def main():
    frames, out = Path(sys.argv[1]), Path(sys.argv[2])
    out.mkdir(parents=True, exist_ok=True)
    palette_img = Image.new("P", (1, 1))
    palette = list(OFF + LIT + EDGE + FRAME + TEXT)
    palette_img.putpalette(palette + [0] * (768 - len(palette)))

    gif, durations = [], []
    for line in (frames / "index.tsv").read_text().splitlines():
        name, ms, still_name, caption = line.split("\t")
        scr = screen(frames / name)
        if still_name:
            still(scr).save(out / f"{still_name}.png", optimize=True)
        gif.append(gif_frame(scr, caption).quantize(palette=palette_img, dither=Image.Dither.NONE))
        durations.append(int(ms))

    gif[0].save(out / "tour.gif", save_all=True, append_images=gif[1:], duration=durations, loop=0,
                optimize=True, disposal=1)
    print(f"{len(gif)} frames -> {out / 'tour.gif'}")


if __name__ == "__main__":
    main()
