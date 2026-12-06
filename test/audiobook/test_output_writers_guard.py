"""Only the Audio Output screen's actions write the output, the switch and the saved headphones; only main.cpp
runs the boot and sleep module steps.

Rules for src/ and lib/:
(a) audio.output, btOn, headsetAddress and headsetName are written only in src/audio/AudioOutput.cpp and
    src/audio/AudioSettings.h.
(b) AudioOutput.cpp writes neither audio.output nor btOn itself: both change only through applyChoiceEdit().
    Saving a pick still writes the headset fields there.
(c) applyChoiceEdit() is called exactly once, in AudioOutput.cpp, inside a function that takes a UserChoice:
    the signature that starts at the nearest earlier column-0 function line. Its definition in AudioSettings.h
    is not a call.
(d) restoreChosen() and parkForSleep() are called only in src/main.cpp. Their declarations and definitions in
    src/audio/AudioOutput.h and .cpp are not calls.

A write is an assignment (also through an index, such as [0] =) or the field as the first argument of a
string or memory copy. btOn and the headset fields are names only the settings use, so they are matched on any
object and an alias such as saved.headsetName counts. The output is matched as audio.output, because other
structs (Choice among them) have an output member of their own. An alias of the settings struct
(auto& a = SETTINGS.audio; a.output = 1;) is not caught.
"""

from pathlib import Path
import re
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SCAN_DIRS = ("src", "lib")
EXTENSIONS = {".c", ".cc", ".cpp", ".h", ".hpp", ".ino"}
OWNER = "src/audio/AudioOutput.cpp"
OWNER_HEADER = "src/audio/AudioOutput.h"
SETTINGS = "src/audio/AudioSettings.h"
MAIN = "src/main.cpp"
ALLOWED = {OWNER, SETTINGS}

# Comments and string or character literals; removed before matching, keeping the line count.
_NOISE = re.compile(
    r"//[^\n]*"
    r"|/\*.*?\*/"
    r'|\b(?:u8|u|U|L)?R"([^()\\\s]{0,16})\(.*?\)\1"'
    r'|"(?:\\.|[^"\\\n])*"'
    r"|'(?:\\.|[^'\\\n])*'",
    re.S,
)

_OUTPUT = r"\baudio\s*(?:\.|->)\s*output\b"
_SWITCH = r"(?:\.|->)\s*btOn\b"
_HEADSET = r"(?:\.|->)\s*headset(?:Address|Name)\b"
_FIELD = rf"(?:{_OUTPUT}|{_SWITCH}|{_HEADSET})"
_CHOICE_FIELD = rf"(?:{_OUTPUT}|{_SWITCH})"
# `=` or a compound assignment after an optional index; never ==, !=, <= or >=.
_ASSIGNED = r"\s*(?:\[[^\]]*\])?\s*(?:<<|>>|[-+*/%&|^])?=(?!=)"
# A copy call whose first argument holds the field.
_COPY_INTO = r"\b(?:strn?cpy|strlcpy|strn?cat|memcpy|memmove|memset|v?sn?printf)\s*\(\s*[^,;]*?"

_WRITE = re.compile(rf"{_FIELD}{_ASSIGNED}|{_COPY_INTO}{_FIELD}")
_CHOICE_WRITE = re.compile(rf"{_CHOICE_FIELD}{_ASSIGNED}|{_COPY_INTO}{_CHOICE_FIELD}")

EDIT = "applyChoiceEdit"
MODULE_STEPS = ("restoreChosen", "parkForSleep")
# Words before a name that make it a statement, not a declaration: `return parkForSleep(...)` is a call.
_STATEMENT_WORDS = {"return", "else", "do", "case", "throw", "co_return", "co_await", "co_yield", "new", "delete"}
# Before a declared name: optional [[attributes]], one or more type words (a * or & only attached to a word, so
# `a && f(` stays a call), then optional Class:: qualifiers.
_DECLARATION_PREFIX = re.compile(r"\s*(?:\[\[[^\]]*\]\]\s*)*(?:[A-Za-z_][\w:<>,]*[*&]?\s+)+(?:[A-Za-z_]\w*::)*")
# A column-0 line that may start a function: an identifier first and a parenthesis later. Preprocessor
# lines and closing braces do not match.
_FUNCTION_LINE = re.compile(r"[A-Za-z_][^;]*\(")


def _strip_noise(text):
    def blank(match):
        token = match.group(0)
        return "\n" * token.count("\n") if token.startswith("/") else '""' + "\n" * token.count("\n")

    return _NOISE.sub(blank, text)


def _hits(pattern, text):
    clean = _strip_noise(text)
    return [(clean.count("\n", 0, m.start()) + 1, " ".join(m.group(0).split())) for m in pattern.finditer(clean)]


def find_writes(text):
    """(line, text) of every write to the four fields."""
    return _hits(_WRITE, text)


def choice_writes(text):
    """(line, text) of every write to audio.output or btOn."""
    return _hits(_CHOICE_WRITE, text)


def _is_declaration(prefix):
    match = _DECLARATION_PREFIX.fullmatch(prefix)
    return match is not None and not _STATEMENT_WORDS.intersection(re.findall(r"\w+", prefix))


def calls(name, text, skip_declarations=False):
    """(line, line text) of every call of `name`. With skip_declarations, a declaration or definition (type
    words before the name) does not count."""
    clean = _strip_noise(text)
    lines = clean.split("\n")
    found = []
    for m in re.finditer(rf"\b{name}\s*\(", clean):
        line = clean.count("\n", 0, m.start()) + 1
        prefix = clean[clean.rfind("\n", 0, m.start()) + 1 : m.start()]
        if skip_declarations and _is_declaration(prefix):
            continue
        found.append((line, " ".join(lines[line - 1].split())))
    return found


def enclosing_signature(text, line):
    """The signature, up to its opening brace, of the function around `line` (1-based): the nearest earlier
    column-0 line that starts a definition. Empty when there is none."""
    lines = _strip_noise(text).split("\n")
    for start in range(min(line, len(lines)) - 1, -1, -1):
        if not _FUNCTION_LINE.match(lines[start]):
            continue
        rest = "\n".join(lines[start:])
        end = re.search(r"[{;]", rest)
        # A `;` before the brace: a declaration or statement, not a definition.
        if end and end.group(0) == "{":
            return " ".join(rest[: end.start()].split())
    return ""


def _sources(root):
    for top in SCAN_DIRS:
        for path in sorted((root / top).rglob("*")):
            if path.suffix in EXTENSIONS and path.is_file():
                yield path.relative_to(root).as_posix(), path.read_text(encoding="utf-8", errors="replace")


def check(root):
    """Every broken rule under `root`; empty when the rules hold."""
    problems = [f"{top}/ is missing under {root}" for top in SCAN_DIRS if not (root / top).is_dir()]
    if not (root / OWNER).is_file():
        problems.append(f"{OWNER} is missing under {root}")
    edit_calls = []
    for rel, text in _sources(root):
        if rel == OWNER:
            for line, write in choice_writes(text):
                problems.append(f"{rel}:{line}: (b) written directly, not through {EDIT}(): {write}")
        if rel not in ALLOWED:
            problems += [f"{rel}:{line}: (a) written outside OutputLink: {write}" for line, write in find_writes(text)]
        for line, code in calls(EDIT, text, skip_declarations=rel == SETTINGS):
            edit_calls.append((rel, line))
            if rel != OWNER:
                problems.append(f"{rel}:{line}: (c) {EDIT}() called outside {OWNER}: {code}")
            elif not re.search(r"\bUserChoice\b", enclosing_signature(text, line)):
                problems.append(f"{rel}:{line}: (c) {EDIT}() called in a function without a UserChoice: {code}")
        if rel == MAIN:
            continue
        for step in MODULE_STEPS:
            for line, code in calls(step, text, skip_declarations=rel in (OWNER, OWNER_HEADER)):
                problems.append(f"{rel}:{line}: (d) {step}() called outside {MAIN}: {code}")
    if len(edit_calls) != 1:
        places = ", ".join(f"{rel}:{line}" for rel, line in edit_calls) or "none"
        problems.append(f"(c) {len(edit_calls)} calls of {EDIT}(); expected exactly one, in {OWNER} ({places})")
    return problems


class PlantedLinesTest(unittest.TestCase):
    WRITES = [
        "SETTINGS.audio.output = 1;",
        "audio.output = AudioSettings::OUTPUT_SPEAKER;",
        "SETTINGS.audio.output |= 1;",
        "SETTINGS.audio.output =\n    value;",
        "SETTINGS.audio.btOn = false;",
        "x.btOn = on;",
        "settings->btOn ^= true;",
        "SETTINGS.audio.headsetAddress[0] = '\\0';",
        "saved.headsetName[sizeof(saved.headsetName) - 1] = '\\0';",
        "settings->headsetName[0] = 0;",
        "strncpy(SETTINGS.audio.headsetName, name, sizeof(SETTINGS.audio.headsetName) - 1);",
        "std::strncpy(\n    SETTINGS.audio.headsetName,\n    name, 4);",
        "memcpy(s.headsetAddress, address, sizeof(s.headsetAddress));",
        "strcpy(audio.headsetAddress, pick);",
        'snprintf(SETTINGS.audio.headsetName, sizeof(SETTINGS.audio.headsetName), "%s", name);',
        "memcpy(&SETTINGS.audio.output, &value, 1);",
        "memset(&SETTINGS.audio.btOn, 0, 1);",
    ]
    NOT_WRITES = [
        "if (SETTINGS.audio.output == 1) return;",
        "if (SETTINGS.audio.headsetAddress[0] != '\\0') return;",
        "ok = SETTINGS.audio.output <= 1 && SETTINGS.audio.output >= 0;",
        "strncpy(buf, SETTINGS.audio.headsetName, sizeof(buf) - 1);",
        "snprintf(text, sizeof(text), \"%s\", SETTINGS.audio.headsetName);",
        "same = strcmp(halAudio.connectedAddress(), saved.headsetAddress) == 0;",
        "this->output = &output;",
        "c.output = OutputKind::Bluetooth;",
        "headsetAddress = address;",
        "isHeadphones = halAudio.output() == HalAudio::Output::Headphones;",
        "bool btOn = false;",
        "if (SETTINGS.audio.btOn) return;",
        "if (!c.headphonesOn) return OutputCause::HeadphonesOff;",
        "c.headphonesOn = false;",
        "const bool on = OUTPUT_LINK.headphonesOn();",
        "OUTPUT_LINK.setHeadphonesOn(token, true);",
        "return Choice{.output = chosen(), .haveHeadset = haveHeadset(), .headphonesOn = headphonesOn()};",
        "// SETTINGS.audio.output = 1;",
        "/* audio.headsetName[0] = 0;\n   audio.output = 1; */",
        'LOG_INF("OUT", "audio.output = %d", v);',
        'const char* json = R"(audio.output = 1)";',
    ]

    def test_each_write_is_found(self):
        for line in self.WRITES:
            with self.subTest(line=line):
                self.assertEqual(len(find_writes(line)), 1)

    def test_reads_comments_and_strings_are_not_writes(self):
        for line in self.NOT_WRITES:
            with self.subTest(line=line):
                self.assertEqual(find_writes(line), [])

    def test_line_numbers_survive_stripped_comments(self):
        text = "/* one\n two */\nint a;\nSETTINGS.audio.output = 1;\n"
        self.assertEqual(find_writes(text), [(4, "audio.output =")])

    def test_choice_writes_leave_out_the_headset(self):
        text = (
            "SETTINGS.audio.output = v;\n"
            "if (SETTINGS.audio.output != v) {}\n"
            "SETTINGS.audio.headsetName[0] = 0;\n"
            "c.output = Speaker;\n"
            "audio.btOn = on;\n"
        )
        self.assertEqual([line for line, _ in choice_writes(text)], [1, 5])

    def test_declarations_are_not_calls(self):
        for line in [
            "  bool restoreChosen();",
            "bool OutputLink::parkForSleep(const uint32_t budgetMs) {",
            "inline ChoiceChange applyChoiceEdit(AudioSettings& s, const ChoiceEdit edit) {",
            "[[nodiscard]] bool restoreChosen();",
            "  static OutputLink& parkForSleep(uint32_t budgetMs);",
        ]:
            name = re.search(r"(restoreChosen|parkForSleep|applyChoiceEdit)", line).group(1)
            with self.subTest(line=line):
                self.assertEqual(calls(name, line, skip_declarations=True), [])
                self.assertEqual(len(calls(name, line)), 1)

    def test_calls_are_found(self):
        for line in [
            "  OUTPUT_LINK.restoreChosen();",
            "  return parkForSleep(SLEEP_PARK_MS);",
            "  else parkForSleep(1);",
            "  linked && parkForSleep(1);",
            "  total * parkForSleep(1);",
            "  mask & restoreChosen();",
            "  if (OUTPUT_LINK.parkForSleep(3000)) {}",
            "  (void)restoreChosen();",
            "  applyChoiceEdit(SETTINGS.audio, edit);",
            "  const ChoiceChange change = applyChoiceEdit(SETTINGS.audio, edit);",
            "  audiobook::applyChoiceEdit(SETTINGS.audio, edit);",
        ]:
            name = re.search(r"(restoreChosen|parkForSleep|applyChoiceEdit)", line).group(1)
            with self.subTest(line=line):
                self.assertEqual(len(calls(name, line, skip_declarations=True)), 1)

    def test_calls_in_comments_and_strings_are_ignored(self):
        text = '// The only caller of applyChoiceEdit(): saves.\nLOG_INF("OUT", "applyChoiceEdit(%d)", 1);\n'
        self.assertEqual(calls(EDIT, text), [])

    def test_signature_spans_wrapped_parameters(self):
        text = (
            "void OutputLink::applyChoice(const ChoiceEdit edit,\n"
            "                             UserChoice) {\n"
            "#if X\n"
            "  applyChoiceEdit(SETTINGS.audio, edit);\n"
            "#endif\n"
            "}\n"
        )
        self.assertIn("UserChoice", enclosing_signature(text, 4))

    def test_signature_skips_column_0_statements(self):
        text = "void OutputLink::tick(bool storageFree) {\nTRACE(UserChoice);\n  applyChoiceEdit(a, e);\n}\n"
        self.assertEqual(enclosing_signature(text, 3), "void OutputLink::tick(bool storageFree)")


class PlantedTreeTest(unittest.TestCase):
    APPLY = (
        "void OutputLink::applyChoice(UserChoice, const ChoiceEdit edit) {\n"
        "  applyChoiceEdit(SETTINGS.audio, edit);\n"
        "}\n"
    )
    TICK = "void OutputLink::tick(bool storageFree) {\n  applyChoiceEdit(SETTINGS.audio, ChoiceEdit::Forget);\n}\n"
    OWNER_STEPS = (
        "bool OutputLink::restoreChosen() {\n  return true;\n}\n"
        "bool OutputLink::parkForSleep(const uint32_t budgetMs) {\n  return budgetMs > 0;\n}\n"
    )
    PICK_SAVE = "void OutputLink::savePick() {\n  SETTINGS.audio.headsetName[0] = '\\0';\n}\n"

    def tree(self, owner=None, files=None):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        (root / "lib").mkdir()
        (root / "src" / "audio").mkdir(parents=True)
        if owner is None:
            owner = self.PICK_SAVE + self.APPLY + self.OWNER_STEPS
        (root / OWNER).write_text(owner)
        (root / OWNER_HEADER).write_text(
            "class OutputLink {\n  bool restoreChosen();\n  bool parkForSleep(uint32_t budgetMs);\n};\n"
        )
        (root / SETTINGS).write_text(
            "inline ChoiceChange applyChoiceEdit(AudioSettings& s, const ChoiceEdit edit) {\n"
            "  s.output = 0;\n  s.btOn = false;\n  s.headsetAddress[0] = '\\0';\n  return {};\n}\n"
        )
        (root / MAIN).write_text(
            "void setup() {\n  OUTPUT_LINK.restoreChosen();\n}\n"
            "void enterDeepSleep() {\n  OUTPUT_LINK.parkForSleep(audiobook::SLEEP_PARK_MS);\n}\n"
        )
        for rel, text in (files or {}).items():
            (root / rel).parent.mkdir(parents=True, exist_ok=True)
            (root / rel).write_text(text)
        return root

    def test_valid_tree_passes(self):
        self.assertEqual(check(self.tree()), [])

    def test_reads_elsewhere_pass(self):
        files = {"src/Other.cpp": "if (SETTINGS.audio.output == 1 && SETTINGS.audio.btOn) {}\n"}
        self.assertEqual(check(self.tree(files=files)), [])

    def test_write_elsewhere_fails(self):
        problems = check(self.tree(files={"src/Other.cpp": "int x;\nSETTINGS.audio.headsetAddress[0] = '\\0';\n"}))
        self.assertEqual(len(problems), 1)
        self.assertIn("src/Other.cpp:2: (a)", problems[0])

    def test_switch_write_elsewhere_fails(self):
        files = {"lib/AudioCore/Policy.h": "void f(AudioSettings& saved) {\n  saved.btOn = on;\n}\n"}
        problems = check(self.tree(files=files))
        self.assertEqual(len(problems), 1)
        self.assertIn("lib/AudioCore/Policy.h:2: (a)", problems[0])

    def test_choice_fields_are_not_the_switch(self):
        files = {"lib/AudioCore/Policy.h": "void f(Choice& c) {\n  c.headphonesOn = on;\n}\n"}
        choice = (
            "audiocore::Choice OutputLink::choice() const {\n"
            "  return audiocore::Choice{.output = chosen(), .haveHeadset = haveHeadset(), .headphonesOn = on()};\n"
            "}\n"
        )
        owner = self.PICK_SAVE + self.APPLY + self.OWNER_STEPS + choice
        self.assertEqual(check(self.tree(owner=owner, files=files)), [])

    def test_output_write_in_owner_fails(self):
        choose = "void OutputLink::chooseOutput(UserChoice, OutputKind output) {\n  SETTINGS.audio.output = 1;\n}\n"
        problems = check(self.tree(owner=self.APPLY + choose))
        self.assertEqual(len(problems), 1)
        self.assertIn(f"{OWNER}:5: (b)", problems[0])

    def test_switch_write_in_owner_fails(self):
        switch = "void OutputLink::setHeadphonesOn(UserChoice, bool on) {\n  SETTINGS.audio.btOn = on;\n}\n"
        problems = check(self.tree(owner=self.APPLY + switch))
        self.assertEqual(len(problems), 1)
        self.assertIn("(b)", problems[0])

    def test_edit_outside_a_user_choice_fails(self):
        problems = check(self.tree(owner=self.TICK))
        self.assertEqual(len(problems), 1)
        self.assertIn(f"{OWNER}:2: (c)", problems[0])

    def test_two_edits_fail(self):
        problems = check(self.tree(owner=self.APPLY + self.APPLY.replace("applyChoice(", "applyOther(")))
        self.assertEqual(len(problems), 1)
        self.assertIn("(c) 2 calls", problems[0])

    def test_no_edit_fails(self):
        problems = check(self.tree(owner=self.PICK_SAVE))
        self.assertEqual(len(problems), 1)
        self.assertIn("(c) 0 calls", problems[0])

    def test_edit_elsewhere_fails(self):
        problems = check(self.tree(files={"src/activities/X.cpp": self.APPLY}))
        self.assertTrue(any("src/activities/X.cpp:2: (c)" in p for p in problems), problems)
        self.assertTrue(any("(c) 2 calls" in p for p in problems), problems)

    def test_module_step_elsewhere_fails(self):
        files = {"src/activities/X.cpp": "void f() {\n  OUTPUT_LINK.restoreChosen();\n}\n"}
        problems = check(self.tree(files=files))
        self.assertEqual(len(problems), 1)
        self.assertIn("src/activities/X.cpp:2: (d)", problems[0])

    def test_module_step_called_inside_the_owner_fails(self):
        owner = self.APPLY + "void OutputLink::tick(bool storageFree) {\n  parkForSleep(SLEEP_PARK_MS);\n}\n"
        problems = check(self.tree(owner=owner))
        self.assertEqual(len(problems), 1)
        self.assertIn(f"{OWNER}:5: (d)", problems[0])

    def test_missing_tree_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertTrue(check(Path(tmp)))


class RepositoryTest(unittest.TestCase):
    def test_only_the_audio_output_screen_writes_the_choice(self):
        problems = check(ROOT)
        self.assertEqual(problems, [], "\n" + "\n".join(problems))


if __name__ == "__main__":
    unittest.main()
