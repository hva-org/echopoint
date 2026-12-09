#!/usr/bin/env python3
"""Put a 480x800 screen illustration in a device frame and render it to PNG (2x).

Usage, from the repository root (needs rsvg-convert):
  python3 docs/images/echopoint/screens/src/frame.py docs/images/echopoint/screens/src/player.svg docs/images/echopoint/screens/player.png
"""
import re, subprocess, sys, tempfile, pathlib

def frame(src: pathlib.Path, out: pathlib.Path) -> None:
    s = src.read_text()
    m = re.search(r'<svg\b[^>]*>', s)
    body = s[m.end():s.rindex('</svg>')]
    # White becomes paper, as on the panel.
    body = re.sub(r'(["\'(:])(#fff(?:fff)?|white)\b', r'\1#f4f2ec', body, flags=re.I)
    fm = re.search(r'font-family="([^"]+)"', m.group(0))
    font = fm.group(1) if fm else 'Noto Sans, DejaVu Sans, Arial, sans-serif'
    svg = f'''<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="548" height="868" viewBox="0 0 548 868">
  <rect x="1" y="1" width="546" height="866" rx="46" fill="#262930" stroke="#464b56" stroke-width="2"/>
  <svg x="34" y="34" width="480" height="800" viewBox="0 0 480 800" font-family="{font}" overflow="hidden">{body}</svg>
  <text x="274" y="856" font-family="Noto Sans, DejaVu Sans, Arial, sans-serif" font-size="12" fill="#8a8f9a" text-anchor="middle">Illustration</text>
</svg>'''
    with tempfile.TemporaryDirectory() as tmp:
        framed = pathlib.Path(tmp) / 'framed.svg'
        framed.write_text(svg)
        subprocess.run(['rsvg-convert', '-z', '2', '-o', str(out), str(framed)], check=True)

if __name__ == '__main__':
    frame(pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]))
