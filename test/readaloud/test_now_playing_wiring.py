"""The calls that tie the control center's one audio card to the card choice, and the rule that keeps the
idle read-aloud card from stopping an audiobook. Each check fails when its call disappears from its function:

(1) FrontlightPanelActivity::onEnter() takes the card from nowPlayingCard(nowPlayingFacts()).
(2) nowPlayingFacts() fills each fact from its source: a fact left out would pass the model's tests while the
    panel shows the wrong card, and the read-aloud card's Play could then stop an open audiobook.
(3) FrontlightPanelActivity::loop() sends the Confirm key to the card shown, through shownPlayControl(), and
    names no play control itself.
(4) shownPlayControl() gives the read-aloud play control when that card is shown.
(5) Only AudiobookPlayerActivity::onEnter() opens an audiobook: no other file in src/ or lib/ calls
    AUDIOBOOK.open(), the player calls it once, only AudiobookService::open() marks the book open, and the
    service never calls open() itself (so no other service method opens a book).
(6) Only ActivityManager::goToAudiobookPlayer() makes the player, and it replaces the whole stack with it. So
    no audiobook opens while a reader is open, and the idle read-aloud card, shown only while none is open,
    cannot stop one.

Not caught: a call through an alias or a pointer to the service (auto& a = AUDIOBOOK; a.open(...)).

A function is read from its column-0 definition line to the next column-0 closing brace, so the files must
stay clang-formatted. Comments are ignored.
"""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
CENTER = "src/activities/util/FrontlightPanelActivity.cpp"
PLAYER = "src/activities/audio/AudiobookPlayerActivity.cpp"
MANAGER = "src/activities/ActivityManager.cpp"
SERVICE = "src/audio/AudiobookService.cpp"
FILES = (CENTER, PLAYER, MANAGER, SERVICE)
SCAN_DIRS = ("src", "lib")
EXTENSIONS = {".c", ".cc", ".cpp", ".h", ".hpp", ".ino"}

_COMMENTS = re.compile(r"//[^\n]*|/\*.*?\*/", re.S)
_OPENER = re.compile(r"\b(?:AUDIOBOOK|AudiobookService::instance\(\))\s*\.\s*open\s*\(")
# make_unique-style templates, and new with or without a placement such as (std::nothrow).
_PLAYER_MADE = re.compile(r"<\s*AudiobookPlayerActivity\s*>\s*\(|\bnew\b\s*(?:\([^()]*\)\s*)?AudiobookPlayerActivity\b")
_MARKED_OPEN = re.compile(r"\bopen_\s*=\s*true\b")
# An unqualified open( or this->open( inside the service: the service opening a book itself.
_SELF_OPEN = re.compile(r"(?<![\w.>:])open\s*\(|\bthis\s*->\s*open\s*\(")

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
    (5, PLAYER, "AudiobookPlayerActivity::onEnter", (r"\bAUDIOBOOK\.open\s*\(",), (), "does not open the audiobook"),
    (5, SERVICE, "AudiobookService::open", (_MARKED_OPEN.pattern,), (), "does not mark the book open"),
    (6, MANAGER, "ActivityManager::goToAudiobookPlayer",
     (_PLAYER_MADE.pattern, r"\breplaceActivity\s*\(\s*std::move\s*\(\s*player\s*\)\s*\)\s*;"),
     (r"\bpushActivity\b",), "does not make the player and replace the whole stack with it"),
)

# (check, pattern, the one file allowed to match it, once, what is wrong)
ONLY_IN = (
    (5, _OPENER, PLAYER, "AUDIOBOOK.open() is called outside the player, or more than once in it"),
    (6, _PLAYER_MADE, MANAGER, "the audiobook player is made outside goToAudiobookPlayer(), or twice"),
)

# (check, pattern, file, how often it must match there, what is wrong); other files may match.
COUNT_IN = (
    (5, _MARKED_OPEN, SERVICE, 1, "marks the book open outside AudiobookService::open(), or twice"),
    (5, _SELF_OPEN, SERVICE, 0, "calls open() itself"),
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
    clean = {rel: _COMMENTS.sub("", text) for rel, text in texts.items()}
    for number, rel, function, required, forbidden, wrong in CHECKS:
        span = body(clean[rel], function)
        if span is None:
            problems.append(f"({number}) {rel}: no single definition of {function}()")
            continue
        if not all(re.search(p, span) for p in required) or any(re.search(p, span) for p in forbidden):
            problems.append(f"({number}) {rel}: {function}() {wrong}")
    for number, pattern, allowed, wrong in ONLY_IN:
        found = sorted((rel, len(pattern.findall(text))) for rel, text in clean.items() if pattern.search(text))
        if found != [(allowed, 1)]:
            problems.append(f"({number}) {wrong}: {found}")
    for number, pattern, rel, count, wrong in COUNT_IN:
        if len(pattern.findall(clean[rel])) != count:
            problems.append(f"({number}) {rel} {wrong}")
    return problems


def _scan():
    """FILES and every source file in SCAN_DIRS that names the audiobook service or its player."""
    texts = {}
    for top in SCAN_DIRS:
        for path in sorted((ROOT / top).rglob("*")):
            if path.suffix not in EXTENSIONS or not path.is_file():
                continue
            rel = path.relative_to(ROOT).as_posix()
            text = path.read_text(encoding="utf-8", errors="replace")
            if rel in FILES or "AUDIOBOOK" in text or "AudiobookPlayerActivity" in text or "AudiobookService" in text:
                texts[rel] = text
    return texts


_TEXTS = _scan()


def repository():
    return dict(_TEXTS)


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

    def test_5_a_second_opener(self):
        self.assertOnly(5, r"void FrontlightPanelActivity::onEnter\(\) \{",
                        'void FrontlightPanelActivity::onEnter() {\n  AUDIOBOOK.open("/a.m4b");')

    def test_5_the_service_opens_a_book_itself(self):
        self.assertOnly(5, r"bool AudiobookService::open\(const std::string& path\) \{",
                        "bool AudiobookService::openLatest() { return open(openedPath_); }\n\n"
                        "bool AudiobookService::open(const std::string& path) {", rel=SERVICE)

    def test_6_the_player_is_pushed(self):
        self.assertOnly(6, r"replaceActivity\(std::move\(player\)\);", "pushActivity(std::move(player));",
                        rel=MANAGER)

    def test_6_the_player_made_in_a_helper(self):
        self.assertOnly(6, r"(void ActivityManager::goToAudiobookPlayer\(std::string path, const bool autoPlay\) \{\n)"
                        r"  auto player = makeUniqueNoThrow<AudiobookPlayerActivity>\(renderer, mappedInput, "
                        r"std::move\(path\), autoPlay\);",
                        "std::unique_ptr<Activity> ActivityManager::makePlayer(std::string path, bool autoPlay) {\n"
                        "  return makeUniqueNoThrow<AudiobookPlayerActivity>(renderer, mappedInput, path, autoPlay);\n"
                        "}\n\n"
                        "\\1  auto player = makePlayer(std::move(path), autoPlay);", rel=MANAGER)

    def test_6_a_placement_new_player(self):
        self.assertOnly(6, r"void FrontlightPanelActivity::onEnter\(\) \{",
                        "void FrontlightPanelActivity::onEnter() {\n"
                        "  auto* p = new (std::nothrow) AudiobookPlayerActivity(renderer, mappedInput, path, true);")

    def test_6_a_second_player(self):
        self.assertOnly(6, r"void FrontlightPanelActivity::onEnter\(\) \{",
                        "void FrontlightPanelActivity::onEnter() {\n"
                        "  auto p = makeUniqueNoThrow<AudiobookPlayerActivity>(renderer, mappedInput, path, true);")


if __name__ == "__main__":
    unittest.main()
