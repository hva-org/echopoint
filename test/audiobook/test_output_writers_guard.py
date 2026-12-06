"""Only OutputLink and the settings loader write the output choice and the saved headphones.

Under src/ and lib/, audio.output, audio.headsetAddress and audio.headsetName are written only in
src/audio/AudioOutput.cpp and src/audio/AudioSettings.h. AudioOutput.cpp writes audio.output in
exactly one place, chooseOutput(), so no feature can switch the output.

A write is an assignment (also through an index, such as [0] =) or the field as the first argument
of a string or memory copy. The headset fields are matched on any object, so an alias such as
saved.headsetName counts; the output is matched as audio.output, because other structs (OutputLink's
Choice among them) have an output member of their own.
"""

from pathlib import Path
import re
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[2]
SCAN_DIRS = ("src", "lib")
EXTENSIONS = {".c", ".cc", ".cpp", ".h", ".hpp", ".ino"}
OWNER = "src/audio/AudioOutput.cpp"
ALLOWED = {OWNER, "src/audio/AudioSettings.h"}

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
_HEADSET = r"(?:\.|->)\s*headset(?:Address|Name)\b"
_FIELD = rf"(?:{_OUTPUT}|{_HEADSET})"
# `=` or a compound assignment after an optional index; never ==, !=, <= or >=.
_ASSIGNED = r"\s*(?:\[[^\]]*\])?\s*(?:<<|>>|[-+*/%&|^])?=(?!=)"
# A copy call whose first argument holds the field.
_COPY_INTO = r"\b(?:strn?cpy|strlcpy|strn?cat|memcpy|memmove|memset|v?sn?printf)\s*\(\s*[^,;]*?"

_WRITE = re.compile(rf"{_FIELD}{_ASSIGNED}|{_COPY_INTO}{_FIELD}")
_OUTPUT_WRITE = re.compile(rf"{_OUTPUT}{_ASSIGNED}|{_COPY_INTO}{_OUTPUT}")


def _strip_noise(text):
    def blank(match):
        token = match.group(0)
        return "\n" * token.count("\n") if token.startswith("/") else '""' + "\n" * token.count("\n")

    return _NOISE.sub(blank, text)


def _hits(pattern, text):
    clean = _strip_noise(text)
    return [(clean.count("\n", 0, m.start()) + 1, " ".join(m.group(0).split())) for m in pattern.finditer(clean)]


def find_writes(text):
    """(line, text) of every write to the three fields."""
    return _hits(_WRITE, text)


def output_writes(text):
    """(line, text) of every write to audio.output."""
    return _hits(_OUTPUT_WRITE, text)


def _sources(root):
    for top in SCAN_DIRS:
        for path in sorted((root / top).rglob("*")):
            if path.suffix in EXTENSIONS and path.is_file():
                yield path.relative_to(root).as_posix(), path


def check(root):
    """Every broken rule under `root`; empty when the rule holds."""
    problems = [f"{top}/ is missing under {root}" for top in SCAN_DIRS if not (root / top).is_dir()]
    owner = root / OWNER
    if not owner.is_file():
        problems.append(f"{OWNER} is missing under {root}")
    else:
        writes = output_writes(owner.read_text(encoding="utf-8", errors="replace"))
        if len(writes) != 1:
            problems.append(f"{OWNER}: {len(writes)} writes to audio.output; expected exactly one, in chooseOutput()")
            problems += [f"  {OWNER}:{line}: {text}" for line, text in writes]
    for rel, path in _sources(root):
        if rel in ALLOWED:
            continue
        for line, text in find_writes(path.read_text(encoding="utf-8", errors="replace")):
            problems.append(f"{rel}:{line}: written outside OutputLink: {text}")
    return problems


class PlantedLinesTest(unittest.TestCase):
    WRITES = [
        "SETTINGS.audio.output = 1;",
        "audio.output = AudioSettings::OUTPUT_SPEAKER;",
        "SETTINGS.audio.output |= 1;",
        "SETTINGS.audio.output =\n    value;",
        "SETTINGS.audio.headsetAddress[0] = '\\0';",
        "saved.headsetName[sizeof(saved.headsetName) - 1] = '\\0';",
        "settings->headsetName[0] = 0;",
        "strncpy(SETTINGS.audio.headsetName, name, sizeof(SETTINGS.audio.headsetName) - 1);",
        "std::strncpy(\n    SETTINGS.audio.headsetName,\n    name, 4);",
        "memcpy(s.headsetAddress, address, sizeof(s.headsetAddress));",
        "strcpy(audio.headsetAddress, pick);",
        'snprintf(SETTINGS.audio.headsetName, sizeof(SETTINGS.audio.headsetName), "%s", name);',
        "memcpy(&SETTINGS.audio.output, &value, 1);",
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

    def test_output_count_ignores_headset_writes_and_reads(self):
        text = (
            "SETTINGS.audio.output = v;\n"
            "if (SETTINGS.audio.output != v) {}\n"
            "SETTINGS.audio.headsetName[0] = 0;\n"
            "c.output = Speaker;\n"
        )
        self.assertEqual([line for line, _ in output_writes(text)], [1])


class PlantedTreeTest(unittest.TestCase):
    def tree(self, owner_writes, other=None):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        root = Path(tmp.name)
        (root / "lib").mkdir()
        (root / "src" / "audio").mkdir(parents=True)
        (root / OWNER).write_text("SETTINGS.audio.headsetName[0] = 0;\n" + "SETTINGS.audio.output = v;\n" * owner_writes)
        (root / "src/audio/AudioSettings.h").write_text("s.output = output;\ns.headsetAddress[0] = '\\0';\n")
        if other is not None:
            (root / "src/Other.cpp").write_text(other)
        return root

    def test_one_owner_write_passes(self):
        self.assertEqual(check(self.tree(1, "if (SETTINGS.audio.output == 1) {}\n")), [])

    def test_no_owner_write_fails(self):
        self.assertTrue(check(self.tree(0)))

    def test_two_owner_writes_fail(self):
        self.assertTrue(check(self.tree(2)))

    def test_write_elsewhere_fails(self):
        problems = check(self.tree(1, "int x;\nSETTINGS.audio.headsetAddress[0] = '\\0';\n"))
        self.assertEqual(len(problems), 1)
        self.assertIn("src/Other.cpp:2:", problems[0])

    def test_missing_tree_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            self.assertTrue(check(Path(tmp)))


class RepositoryTest(unittest.TestCase):
    def test_only_output_link_writes_the_choice(self):
        problems = check(ROOT)
        self.assertEqual(problems, [], "\n" + "\n".join(problems))


if __name__ == "__main__":
    unittest.main()
