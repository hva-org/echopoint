"""The calls that tie the control center's one audio card to the card choice, and a start from it to the
question asked on the page. Each check fails when its call disappears from its function:

(1) FrontlightPanelActivity::onEnter() takes the card from nowPlayingCard(nowPlayingFacts()).
(2) nowPlayingFacts() fills each fact from its source: a fact left out would pass the model's tests while the
    panel shows the wrong card.
(3) FrontlightPanelActivity::loop() sends the Confirm key to the card shown, through shownPlayControl(), and
    names no play control itself: the key used to resume an open audiobook under the read-aloud card.
(4) shownPlayControl() gives the read-aloud play control when that card is shown.
(5) runAudioControl(): an idle read-aloud Play closes the panel while another feature holds the speaker, so the
    page can ask at once.
(6) EpubReaderActivity::readAloudTick() checks startNeedsConfirm() before a requested start, and a start that
    waits for the page goes through askThenStartReadAloud().
(7) askThenStartReadAloud() starts at once only while no other feature holds the speaker, and starts its feature
    on Start.

A function is read from its column-0 definition line to the next column-0 closing brace, so the files must
stay clang-formatted. Comments are ignored.
"""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
CENTER = "src/activities/util/FrontlightPanelActivity.cpp"
READER = "src/activities/reader/EpubReaderActivity.cpp"
FILES = (CENTER, READER)

_COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)

# (check, file, function, required patterns, forbidden patterns, what is wrong)
CHECKS = (
    (1, CENTER, "FrontlightPanelActivity::onEnter",
     (r"\breadAloudShown\s*=\s*audiocore::nowPlayingCard\s*\(\s*nowPlayingFacts\s*\(\s*\)\s*\)\s*==\s*"
      r"audiocore::NowPlayingCard::ReadAloud\s*;",),
     (), "does not take the card from nowPlayingCard(nowPlayingFacts())"),
    (2, CENTER, "nowPlayingFacts",
     (r"\.readAloudSession\s*=\s*READ_ALOUD\.isActive\(\)\s*;",
      r"\.readerOpen\s*=\s*READ_ALOUD\.readerOpen\(\)\s*;",
      r"\.audiobookOpen\s*=\s*AUDIOBOOK\.isOpen\(\)\s*&&\s*book\.open\s*;",
      r"\.audiobookPlaying\s*=\s*book\.playing\s*;",
      r"\.audiobookWaiting\s*=\s*book\.waitingForOutput\s*;",
      r"\.audiobookOutputCause\s*=\s*book\.outputCause\s*!=\s*audiocore::OutputCause::None\s*;",
      r"\.audiobookProblem\s*=\s*book\.problem\s*!=\s*audiobook::PlaybackProblem::None\s*;"),
     (), "does not fill every fact from its source"),
    (3, CENTER, "FrontlightPanelActivity::loop",
     (r"\bconst\s+int\s+control\s*=\s*shownPlayControl\s*\(\s*\)\s*;", r"\brunAudioControl\s*\(\s*control\s*,"),
     (r"AudioControl::PlayPause\b", r"AudioControl::ReadAloudPlayPause\b"),
     "does not send the Confirm key through shownPlayControl() alone"),
    (4, CENTER, "FrontlightPanelActivity::shownPlayControl",
     (r"\bif\s*\(\s*readAloudShown\s*\)\s*return\s+static_cast<int>\(\s*AudioControl::ReadAloudPlayPause\s*\)\s*;",),
     (), "does not give the read-aloud play control under the read-aloud card"),
    (5, CENTER, "FrontlightPanelActivity::runAudioControl",
     (r"ReaderRequest::Start\s*\)\s*;\s*if\s*\(\s*AUDIO_OWNER\.holder\(\)\s*!=\s*audiocore::AudioUser::None\s*\)\s*"
      r"\{[^}]*\bclose\s*\(\s*\)\s*;",),
     (), "does not close the panel for the page's question"),
    (6, READER, "EpubReaderActivity::readAloudTick",
     (r"\bif\s*\(\s*audiocore::startNeedsConfirm\s*\(\s*AUDIO_OWNER\.holder\(\)\s*,\s*readaloud::userOf\s*\(\s*feature"
      r"\s*\)\s*\)\s*\)\s*\{\s*pendingReadAloudStart\s*=\s*true\s*;",
      r"\baskThenStartReadAloud\s*\(\s*readAloud\.chooseFeature\s*\(\s*\*epub\s*\)\s*\)"),
     (), "starts without asking while another feature holds the speaker"),
    (7, READER, "EpubReaderActivity::askThenStartReadAloud",
     (r"\bif\s*\(\s*!audiocore::startNeedsConfirm\s*\(\s*holder\s*,\s*user\s*\)\s*\)\s*\{\s*startReadAloud\s*\("
      r"\s*feature\s*\)\s*;",
      r"\bchoice\s*==\s*0[^}]*\bstartReadAloud\s*\(\s*feature\s*\)\s*;"),
     (), "does not ask before a start that stops another feature"),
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
        self.assertOnly(2, r"facts\.audiobookProblem = book\.problem != audiobook::PlaybackProblem::None;",
                        "facts.audiobookProblem = false;")

    def test_3_confirm_resumes_the_audiobook_first(self):
        self.assertOnly(3, r"const int control = shownPlayControl\(\);",
                        "const int control = static_cast<int>(AudioControl::PlayPause);")

    def test_4_confirm_ignores_the_read_aloud_card(self):
        self.assertOnly(4, r"if \(readAloudShown\) return static_cast<int>\(AudioControl::ReadAloudPlayPause\);")

    def test_5_panel_stays_over_the_question(self):
        self.assertOnly(5, r"if \(AUDIO_OWNER\.holder\(\) != audiocore::AudioUser::None\) \{", "if (false) {")

    def test_6_requested_start_asks_nothing(self):
        self.assertOnly(6, r"if \(audiocore::startNeedsConfirm\(AUDIO_OWNER\.holder\(\), readaloud::userOf\(feature\)\)\) \{",
                        "if (false) {", rel=READER)

    def test_6_waiting_start_asks_nothing(self):
        self.assertOnly(6, r"askThenStartReadAloud\(readAloud\.chooseFeature\(\*epub\)\)",
                        "startReadAloud(readAloud.chooseFeature(*epub))", rel=READER)

    def test_7_start_without_the_question(self):
        self.assertOnly(7, r"if \(!audiocore::startNeedsConfirm\(holder, user\)\) \{", "if (true) {", rel=READER)


if __name__ == "__main__":
    unittest.main()
