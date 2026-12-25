#!/usr/bin/env python3
"""Draw the README pictures: python3 docs/images/draw.py (needs rsvg-convert, Noto Serif and JetBrains Mono).

Every spelling is checked against build/fold-cli first. Text is written as outlines, so readers need no fonts.
"""

import pathlib
import subprocess
from xml.sax.saxutils import escape

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent

RED, DEEP, PAPER, INK = "#d9342b", "#a81f1b", "#ffffff", "#1d1a1a"
MONO = "JetBrainsMono Nerd Font Mono, JetBrains Mono"
SANS_RTL = "Noto Naskh Arabic"

# Name, spelling, typeface, language. The first row also marks what a search for `sakamoto` matches.
NAMES = [
    ("坂本龍一", "sakamotoryuichi", "Noto Serif CJK JP", "ja"),
    ("王菲", "wangfei", "Noto Serif CJK SC", "zh"),
    ("Björk", "bjork", "Noto Serif", "is"),
    ("서울", "seoul", "Noto Serif CJK KR", "ko"),
    ("بيروت", "beirut", SANS_RTL, "ar"),
    ("मुंबई", "mumbai", "Noto Serif Devanagari", "hi"),
    ("Шостакович", "shostakovich", "Noto Serif", "ru"),
    ("เชียงใหม่", "chiangmai", "Noto Serif Thai", "th"),
    ("თბილისი", "tbilisi", "Noto Serif Georgian", "ka"),
]
READINGS = ("東京", "东京", ["toukyou", "tokyo", "dongjing"])


def readings(text: str) -> list[str]:
    run = subprocess.run([ROOT / "build/fold-cli", "--segments"], input=text + "\n", capture_output=True, text=True,
                         check=True)
    return run.stdout.rstrip("\n").split("\x1f")


def text(x, y, size, content, family, fill, lang="en", extra="") -> str:
    return (f'<text x="{x}" y="{y}" font-size="{size}" font-family="{family}" fill="{fill}" xml:lang="{lang}" '
            f'{extra}>{escape(content)}</text>')


def save(name: str, width: int, height: int, body: str) -> None:
    source = (f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" '
              f'viewBox="0 0 {width} {height}">{body}</svg>')
    out = HERE / name
    subprocess.run(["rsvg-convert", "-f", "svg", "-o", out], input=source, text=True, check=True)
    print(out.relative_to(ROOT), out.stat().st_size)


def hero() -> None:
    """A sheet of origami paper: names on the coloured front, their spellings on the back that folds over."""
    width, height, top, step = 1264, 796, 74, 72
    left, edge, crease = 24, 640, 1240
    rows = []
    for i, (name, spelling, family, lang) in enumerate(NAMES):
        y = top + step * i + 48
        if i:
            line = top + step * i
            rows.append(f'<path d="M{left + 52} {line}H{edge}" stroke="#fff" stroke-opacity=".22" stroke-width="1.5"/>')
            rows.append(f'<path d="M{edge + 56} {line}H{crease - 44}" stroke="{RED}" stroke-opacity=".2" '
                        'stroke-width="1.5"/>')
        if i == 0:
            rows.append(f'<rect x="{left + 45}" y="{y - 40}" width="94" height="54" rx="3" fill="#fff"/>')
            rows.append(text(left + 52, y, 40, name[:2], family, RED, lang, 'font-weight="600"'))
            rows.append(text(left + 132 + 12, y, 40, name[2:], family, "#fff", lang, 'font-weight="600"'))
            rows.append(f'<rect x="{edge + 49}" y="{y - 40}" width="188" height="54" rx="3" fill="{RED}"/>')
            rows.append(text(edge + 56, y - 2, 36, spelling[:8], MONO, "#fff", extra='font-weight="600"'))
            rows.append(text(edge + 56 + 173 + 14, y - 2, 36, spelling[8:], MONO, INK))
            continue
        rows.append(text(left + 52, y, 40, name, family, "#fff", lang, 'font-weight="600"'))
        rows.append(text(edge + 56, y - 2, 36, spelling, MONO, INK))
    bottom = top + step * len(NAMES)
    save("names.svg", width, height, f'''
<defs>
 <linearGradient id="front" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#e2463a"/>
  <stop offset="1" stop-color="{RED}"/></linearGradient>
 <linearGradient id="cast" x1="1" y1="0" x2="0" y2="0"><stop offset="0" stop-color="#5a0d0b" stop-opacity=".62"/>
  <stop offset=".35" stop-color="#5a0d0b" stop-opacity=".22"/>
  <stop offset="1" stop-color="#5a0d0b" stop-opacity="0"/></linearGradient>
 <linearGradient id="back" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#ffffff"/>
  <stop offset=".82" stop-color="#f7f3f2"/><stop offset="1" stop-color="#e3d9d7"/></linearGradient>
</defs>
<path d="M{left} {top - 26}H{crease}V{bottom + 26}H{left}Z" fill="url(#front)"/>
<path d="M{edge - 120} {top - 26}H{edge + 6}V{bottom + 26}H{edge - 120}Z" fill="url(#cast)"/>
<path d="M{edge} {top - 50}L{crease} {top - 26}V{bottom + 26}L{edge} {bottom + 50}Z" fill="url(#back)"/>
<path d="M{edge} {top - 50}L{crease} {top - 26}V{bottom + 26}L{edge} {bottom + 50}Z" fill="none"
 stroke="#c9b9b6" stroke-width="1.5"/>
<path d="M{crease} {top - 26}V{bottom + 26}" stroke="{DEEP}" stroke-width="4"/>
{"".join(rows)}''')


def fan() -> None:
    """One text and the strips of paper it opens into, the primary fold in the colour of the sheet."""
    source, primary, others = READINGS
    strips = [(primary, "Noto Serif CJK SC", "zh")] + [(other, MONO, "en") for other in others]
    width, height, pivot_x, pivot_y = 1264, 476, 300, 238
    parts = []
    for i, (content, family, lang) in reversed(list(enumerate(strips))):
        angle = -12 + 8 * i
        front = i == 0
        fill, ink = (DEEP, "#fff") if front else ("url(#strip)", INK)
        size, base = (52, 18) if front else (46, 14)
        parts.append(f'<g transform="rotate({angle} {pivot_x} {pivot_y})">'
                     f'<path d="M{pivot_x} {pivot_y - 40}H1120V{pivot_y + 40}H{pivot_x}Z" fill="{fill}" '
                     f'stroke="#c9b9b6" stroke-width="{0 if front else 1.5}"/>'
                     + text(780, pivot_y + base, size, content, family, ink, lang, 'font-weight="600"' if front else "")
                     + "</g>")
    save("readings.svg", width, height, f'''
<defs>
 <linearGradient id="strip" x1="0" y1="0" x2="1" y2="0"><stop offset="0" stop-color="#d8cbc8"/>
  <stop offset=".35" stop-color="#f7f3f2"/><stop offset="1" stop-color="#ffffff"/></linearGradient>
 <linearGradient id="front" x1="0" y1="0" x2="1" y2="1"><stop offset="0" stop-color="#e2463a"/>
  <stop offset="1" stop-color="{RED}"/></linearGradient>
</defs>
{"".join(parts)}
<path d="M24 98H304V378H24Z" fill="url(#front)"/>
{text(66, 272, 98, source, "Noto Serif CJK JP", "#fff", "ja", 'font-weight="600"')}''')


def main() -> None:
    for name, spelling, _, _ in NAMES:
        assert spelling in readings(name), (name, readings(name))
    source, primary, others = READINGS
    assert readings(source) == [primary, *others], readings(source)
    hero()
    fan()


if __name__ == "__main__":
    main()
