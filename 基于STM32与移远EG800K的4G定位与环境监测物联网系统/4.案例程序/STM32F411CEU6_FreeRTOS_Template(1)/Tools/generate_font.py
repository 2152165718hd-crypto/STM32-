"""Regenerate only the Chinese glyphs used by the interface, using a local font."""
import argparse
from pathlib import Path
import sys
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "Tools/.deps"))
from PIL import Image, ImageDraw, ImageFont


def rasterize_glyph(font, char):
    # Find the actual ink on a roomy canvas before placing it in a 16px cell.
    # A negative fixed origin used to discard the top two rows of many glyphs.
    canvas = Image.new("1", (64, 64))
    ImageDraw.Draw(canvas).text((24, 24), char, fill=1, font=font)
    bounds = canvas.getbbox()
    if bounds is None:
        raise ValueError(f"Font has no ink for {char!r}")
    ink = canvas.crop(bounds)
    if ink.width > 16 or ink.height > 16:
        raise ValueError(f"Glyph {char!r} cannot fit without clipping: {ink.size}")
    bitmap = Image.new("1", (16, 16))
    bitmap.paste(ink, ((16 - ink.width) // 2, (16 - ink.height) // 2))
    assert sum(v.bit_count() for v in bitmap.tobytes()) == sum(v.bit_count() for v in ink.tobytes()), f"Clipped glyph: {char}"
    return bitmap

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--font", default=r"C:\Windows\Fonts\simsun.ttc")
    args = parser.parse_args()
    target = ROOT / "Drivers/Hardware/ST7735/TFT_Chinese.c"
    original = target.read_text(encoding="utf-8")
    sources = "".join(p.read_text(encoding="utf-8-sig") for p in (ROOT / "Application/ui").glob("*.c"))
    chars = sorted({c for c in sources if '\u4e00' <= c <= '\u9fff'})
    font = ImageFont.truetype(args.font, 16)
    entries = []
    for char in chars:
        bitmap = rasterize_glyph(font, char)
        rows = [sum((int(bool(bitmap.getpixel((x, y)))) << (15 - x)) for x in range(16)) for y in range(16)]
        entries.append(f"    {{0x{ord(char):04X},{{{','.join(f'0x{v:04X}' for v in rows)}}}}}, /* {char} */")
    prefix, tail = original.split("static const chinese_glyph_t glyphs[]={", 1)
    _, renderer = tail.split("};", 1)
    target.write_text(prefix + "static const chinese_glyph_t glyphs[]={\n" + "\n".join(entries) + "\n};" + renderer, encoding="utf-8")
    print(f"Generated {len(chars)} Chinese glyphs.")

if __name__ == "__main__":
    main()
