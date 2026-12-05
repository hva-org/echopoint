"""Run with python3 test/test_read_aloud_shades.py (requires a host C++ compiler).

Compiles addMediumShadeDots from EpubReaderActivity.cpp against a renderer stub that inks the
renderer's light gray pattern, then checks that the medium read-aloud shade inks 6 of every 16
pixels, lies between the light and dark gray patterns, and never draws outside its rect.
"""

from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src/activities/reader/EpubReaderActivity.cpp").read_text()
helper = "void addMediumShadeDots(" + source.split("void addMediumShadeDots(", 1)[1].split("\n}\n", 1)[0] + "\n}\n"
harness = r"""
#include <cassert>
#include <cstdio>
#include <initializer_list>
constexpr int SIZE = 64;
struct GfxRenderer {
  mutable bool ink[SIZE][SIZE] = {};
  mutable int outside = 0;
  int left = 0, top = 0, right = 0, bottom = 0;
  // No UI scale here: the rect is already in panel pixels.
  void physicalRect(int&, int&, int&, int&) const {}
  struct PhysicalScope {
    explicit PhysicalScope(const GfxRenderer&) {}
  };
  void drawPixel(int x, int y, bool state) const {
    assert(state);
    if (x < left || x >= right || y < top || y >= bottom) ++outside;
    ink[y][x] = true;
  }
  // GfxRenderer's LightGray rule: x and y even, in absolute coordinates.
  void fillLightGray(int x, int y, int w, int h) const {
    for (int py = y; py < y + h; ++py)
      for (int px = x; px < x + w; ++px) ink[py][px] = (px % 2 == 0) && (py % 2 == 0);
  }
};
""" + helper + r"""
int main() {
  static const int bayer[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9}, {15, 7, 13, 5}};
  for (int x = 0; x < 8; ++x) {
    for (int y = 0; y < 8; ++y) {
      for (int w : {1, 3, 7, 16, 29}) {
        for (int h : {1, 2, 5, 16, 27}) {
          GfxRenderer r;
          r.left = x; r.top = y; r.right = x + w; r.bottom = y + h;
          r.fillLightGray(x, y, w, h);
          addMediumShadeDots(r, x, y, w, h);
          assert(r.outside == 0);
          for (int py = y; py < y + h; ++py) {
            for (int px = x; px < x + w; ++px) {
              const bool medium = bayer[py & 3][px & 3] < 6;
              assert(r.ink[py][px] == medium);
              if ((px % 2 == 0) && (py % 2 == 0)) assert(medium);  // light gray is inside
              if (medium) assert((px + py) % 2 == 0);               // inside dark gray
            }
          }
        }
      }
    }
  }
  GfxRenderer r;
  r.right = r.bottom = 16;
  r.fillLightGray(0, 0, 16, 16);
  addMediumShadeDots(r, 0, 0, 16, 16);
  int count = 0;
  for (int py = 0; py < 16; ++py)
    for (int px = 0; px < 16; ++px) count += r.ink[py][px];
  assert(count == 6 * 16);  // 6 of every 16 pixels
  std::puts("Medium read-aloud shade checks passed");
}
"""
with tempfile.TemporaryDirectory() as directory:
    cpp = Path(directory) / "shades.cpp"
    executable = Path(directory) / "shades"
    cpp.write_text(harness)
    subprocess.run(["c++", "-std=c++20", "-Wall", "-Wextra", "-Werror", str(cpp), "-o", str(executable)], check=True)
    subprocess.run([str(executable)], check=True)
