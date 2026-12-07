"""The calls that hold the read-aloud highlight watch together, outside the pure rules in lib/AudioCore/ShadeOwed.h.
Each check fails when its call disappears from its function:

(1) EpubReaderActivity::watchReadAloud() counts a start's held sound as owed (READ_ALOUD.waitsForShade()): without
    it, a start held before the reader has a unit stays silent with no pause.
(2) EpubReaderActivity::applyReadAloudAction() settles each unit while the highlight style is Off: without it, the
    style Off pauses every session after 5 s.
(3) EpubReaderActivity::drawReadAloudHighlight() reports the unit it paints (noteShown()): without it, every unit
    stays owed.
(4) ReadAloudService::resume() clears the hold: Play after a stall pause starts the sound.

A function is read from its column-0 definition line to the next column-0 closing brace, so the files must stay
clang-formatted. Comments are ignored.
"""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
READER = "src/activities/reader/EpubReaderActivity.cpp"
SERVICE = "src/audio/ReadAloudService.cpp"
FILES = (READER, SERVICE)

_COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)

# (check, file, function, required patterns, what is missing)
CHECKS = (
    (1, READER, "EpubReaderActivity::watchReadAloud", (r"\bREAD_ALOUD\.waitsForShade\s*\(\s*\)",),
     "does not count a held start as owed (READ_ALOUD.waitsForShade())"),
    (2, READER, "EpubReaderActivity::applyReadAloudAction",
     (r"if\s*\([^;{]*HighlightStyle::Off[^;{]*\)\s*readAloud\.settleShade\s*\(\s*\)\s*;",),
     "does not settle units while the style is Off"),
    (3, READER, "EpubReaderActivity::drawReadAloudHighlight", (r"\breadAloud\.noteShown\s*\(",),
     "does not report the unit it paints (readAloud.noteShown())"),
    (4, SERVICE, "ReadAloudService::resume", (r"\bholdForShade_\s*=\s*false\s*;",),
     "does not clear the start's hold (holdForShade_ = false)"),
)


def body(text, name):
    """The body of the one column-0 definition of `name`, or None."""
    found = []
    for m in re.finditer(rf"(?m)^[^\n]*\b{re.escape(name)}\s*\(", text):
        if m.group(0).startswith((" ", "\t")):
            continue
        open_brace = text.find("{", m.end())
        semicolon = text.find(";", m.end())
        if open_brace < 0 or (0 <= semicolon < open_brace):
            continue  # a declaration
        close = re.compile(r"(?m)^\}[ \t]*$").search(text, open_brace)
        if close:
            found.append(text[open_brace : close.end()])
    return found[0] if len(found) == 1 else None


def check_files(texts):
    """Every broken rule in `texts` (path -> source); empty when the wiring holds."""
    problems = [f"{rel} is missing" for rel in FILES if rel not in texts]
    if problems:
        return problems
    clean = {rel: _COMMENTS.sub("", texts[rel]) for rel in FILES}
    for number, rel, function, patterns, missing in CHECKS:
        span = body(clean[rel], function)
        if span is None:
            problems.append(f"({number}) {rel}: no single definition of {function}()")
            continue
        if not all(re.search(p, span) for p in patterns):
            problems.append(f"({number}) {rel}: {function}() {missing}")
    return problems


def repository():
    return {rel: (ROOT / rel).read_text(encoding="utf-8") for rel in FILES if (ROOT / rel).is_file()}


class RepositoryTest(unittest.TestCase):
    def test_the_watch_is_wired(self):
        problems = check_files(repository())
        self.assertEqual(problems, [], "\n" + "\n".join(problems))


class RevertTest(unittest.TestCase):
    """Each rule's line removed from the real source fails that rule alone."""

    def assertOnly(self, number, rel, pattern):
        texts = repository()
        changed, count = re.subn(pattern, "", texts[rel])
        self.assertEqual(count, 1, f"the pattern for check {number} must match once in {rel}")
        texts[rel] = changed
        problems = check_files(texts)
        self.assertTrue(problems, f"check {number} passed without its line")
        self.assertEqual([p for p in problems if not p.startswith(f"({number})")], [], problems)

    def test_1_held_start_owed(self):
        self.assertOnly(1, READER, r"\s*\|\|\s*READ_ALOUD\.waitsForShade\s*\(\s*\)")

    def test_2_style_off_settles(self):
        self.assertOnly(2, READER, r"\n[ \t]*if \(SETTINGS\.readAloud\.highlight == readaloud::HighlightStyle::Off\) "
                                   r"readAloud\.settleShade\(\);")

    def test_3_paint_reported(self):
        self.assertOnly(3, READER, r"\n[ \t]*readAloud\.noteShown\(mark\.unit\);")

    def test_4_resume_clears_the_hold(self):
        self.assertOnly(4, SERVICE, r"\n[ \t]*holdForShade_ = false;  // only a start waits for the highlight")


if __name__ == "__main__":
    unittest.main()
