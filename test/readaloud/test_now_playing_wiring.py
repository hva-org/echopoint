"""The calls that tie the control center's one audio card to the card choice. Each check fails when its call
disappears from its function:

(1) FrontlightPanelActivity::onEnter() takes the card from nowPlayingCard(nowPlayingFacts()).
(2) nowPlayingFacts() fills each fact from its source: a fact left out would pass the model's tests while the
    panel shows the wrong card, and the read-aloud card's Play could then stop an open audiobook.
(3) FrontlightPanelActivity::loop() sends the Confirm key to the card shown, through shownPlayControl(), and
    names no play control itself.
(4) shownPlayControl() gives the read-aloud play control when that card is shown.

A function is read from its column-0 definition line to the next column-0 closing brace, so the files must
stay clang-formatted. Comments are ignored.
"""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
CENTER = "src/activities/util/FrontlightPanelActivity.cpp"
FILES = (CENTER,)

_COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)

# (check, file, function, required patterns, forbidden patterns, what is wrong)
CHECKS = (
    (1, CENTER, "FrontlightPanelActivity::onEnter",
     (r"\breadAloudShown\s*=\s*audiocore::nowPlayingCard\s*\(\s*nowPlayingFacts\s*\(\s*\)\s*\)\s*==\s*"
      r"audiocore::NowPlayingCard::ReadAloud\s*;",),
     (), "does not take the card from nowPlayingCard(nowPlayingFacts())"),
    (2, CENTER, "nowPlayingFacts",
     (r"\.readAloudSession\s*=\s*READ_ALOUD\.isActive\(\)\s*;",
      r"\.audiobookOpen\s*=\s*AUDIOBOOK\.isOpen\(\)\s*;",
      r"\.readerOpen\s*=\s*READ_ALOUD\.readerOpen\(\)\s*;"),
     (), "does not fill every fact from its source"),
    (3, CENTER, "FrontlightPanelActivity::loop",
     (r"\bconst\s+int\s+control\s*=\s*shownPlayControl\s*\(\s*\)\s*;", r"\brunAudioControl\s*\(\s*control\s*,"),
     (r"AudioControl::PlayPause\b", r"AudioControl::ReadAloudPlayPause\b"),
     "does not send the Confirm key through shownPlayControl() alone"),
    (4, CENTER, "FrontlightPanelActivity::shownPlayControl",
     (r"\bif\s*\(\s*readAloudShown\s*\)\s*return\s+static_cast<int>\(\s*AudioControl::ReadAloudPlayPause\s*\)\s*;",),
     (), "does not give the read-aloud play control under the read-aloud card"),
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
    for number, rel, function, required, forbidden, wrong in CHECKS:
        span = body(clean[rel], function)
        if span is None:
            problems.append(f"({number}) {rel}: no single definition of {function}()")
            continue
        if not all(re.search(p, span) for p in required) or any(re.search(p, span) for p in forbidden):
            problems.append(f"({number}) {rel}: {function}() {wrong}")
    return problems


def repository():
    return {rel: (ROOT / rel).read_text(encoding="utf-8") for rel in FILES if (ROOT / rel).is_file()}


class RepositoryTest(unittest.TestCase):
    def test_the_card_is_wired(self):
        problems = check_files(repository())
        self.assertEqual(problems, [], "\n" + "\n".join(problems))


class RevertTest(unittest.TestCase):
    """Each rule's line changed in the real source fails that rule alone."""

    def assertOnly(self, number, pattern, replacement="", rel=CENTER):
        texts = repository()
        texts[rel], count = re.subn(pattern, replacement, texts[rel])
        self.assertEqual(count, 1, f"the pattern for check {number} must match once in {rel}")
        problems = check_files(texts)
        self.assertTrue(problems, f"check {number} passed without its line")
        self.assertEqual([p for p in problems if not p.startswith(f"({number})")], [], problems)

    def test_1_card_from_the_open_reader(self):
        self.assertOnly(1, r"audiocore::nowPlayingCard\(nowPlayingFacts\(\)\) == audiocore::NowPlayingCard::ReadAloud",
                        "READ_ALOUD.readerOpen()")

    def test_2_a_fact_left_out(self):
        self.assertOnly(2, r"facts\.audiobookOpen = AUDIOBOOK\.isOpen\(\);", "facts.audiobookOpen = false;")

    def test_3_confirm_resumes_the_audiobook_first(self):
        self.assertOnly(3, r"const int control = shownPlayControl\(\);",
                        "const int control = static_cast<int>(AudioControl::PlayPause);")

    def test_4_confirm_ignores_the_read_aloud_card(self):
        self.assertOnly(4, r"if \(readAloudShown\) return static_cast<int>\(AudioControl::ReadAloudPlayPause\);")


if __name__ == "__main__":
    unittest.main()
