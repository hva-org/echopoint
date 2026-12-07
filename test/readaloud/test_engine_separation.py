"""The read-aloud engines stay apart. The voice (Read Aloud, ReadAloudService) and the narration (Read Along,
ReadAlongService) share only the session (ReadAloudSession) and its output (MarkedPcmOutput). Each check fails
when a file names a symbol of the other side:

(1) The Read Along files never name the voice (VOICE_SYMBOLS).
(2) The Read Aloud files never name the narration (NARRATION_SYMBOLS).
(3) The output files name neither feature, nor the session that knows them (OUTPUT_SYMBOLS and both lists).

Names are matched as whole identifiers, outside comments and string or character literals.
"""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
ALONG = ("src/audio/ReadAlongService.h", "src/audio/ReadAlongService.cpp")
ALOUD = ("src/audio/ReadAloudService.h", "src/audio/ReadAloudService.cpp")
OUTPUT = ("src/audio/MarkedPcmOutput.h", "src/audio/MarkedPcmOutput.cpp")
FILES = ALONG + ALOUD + OUTPUT

VOICE_SYMBOLS = (
    "ReadAloudService",
    "READ_ALOUD_VOICE",
    "VoiceId",
    "SpeechItem",
    "enqueue",
    "importLexicon",
    "selfTestRequest",
    "slotQueued_",
    "synthAlive_",
)
NARRATION_SYMBOLS = (
    "ReadAlongService",
    "READ_ALONG",
    "NarrationSpine",
    "NarrationSpinePtr",
    "NarrationTrack",
    "NarrationConfig",
    "narrate",
    "queueNextSpine",
    "startNarration",
    "narr_",
    "clipsLeft_",
)
OUTPUT_SYMBOLS = ("Feature", "ReadAloudSession", "READ_ALOUD")

# (check, files, names they must not use, what the names are)
CHECKS = (
    (1, ALONG, VOICE_SYMBOLS, "the voice"),
    (2, ALOUD, NARRATION_SYMBOLS, "the narration"),
    (3, OUTPUT, OUTPUT_SYMBOLS + VOICE_SYMBOLS + NARRATION_SYMBOLS, "a feature or the session"),
)

# Comments and string or character literals.
_NOISE = re.compile(
    r"//[^\n]*"
    r"|/\*.*?\*/"
    r'|"(?:\\.|[^"\\\n])*"'
    r"|'(?:\\.|[^'\\\n])*'",
    re.S,
)


def strip(text):
    """Blanks comments and literals, keeping line breaks so line numbers stay."""
    return _NOISE.sub(lambda m: re.sub(r"[^\n]", " ", m.group(0)), text)


def check_files(texts):
    """Every broken rule in `texts` (path -> source); empty when the engines stay apart."""
    missing = [rel for rel in FILES if rel not in texts]
    if missing:
        return [f"{rel} is missing" for rel in missing]
    problems = []
    for number, files, names, what in CHECKS:
        pattern = re.compile(r"\b(" + "|".join(re.escape(name) for name in names) + r")\b")
        for rel in files:
            clean = strip(texts[rel])
            for m in pattern.finditer(clean):
                line = clean.count("\n", 0, m.start()) + 1
                problems.append(f"({number}) {rel}:{line}: names {what} ({m.group(1)})")
    return problems


def check(root):
    texts = {rel: (root / rel).read_text(encoding="utf-8") for rel in FILES if (root / rel).is_file()}
    return check_files(texts)


PLANTED = {
    ALONG[0]: """\
// Read-along: the voice (ReadAloudService, READ_ALOUD_VOICE) is not named here.
class ReadAlongService final : public SessionEngine {
  uint32_t narrate(const NarrationSpinePtr& spine, uint32_t clip);
  bool narrated_ = false;
};
#define READ_ALONG readaloud::ReadAlongService::instance()
""",
    ALONG[1]: """\
uint32_t ReadAlongService::narrate(const NarrationSpinePtr& spine, const uint32_t clip) {
  LOG_INF("TTS", "enqueue is the voice's");
  ready = decoder.flush();
  return READ_ALOUD.generation();
}
""",
    ALOUD[0]: """\
// A book with its own narration plays that instead of a voice (ReadAlongService.h, narrate()).
class ReadAloudService final : public SessionEngine {
  bool enqueue(const SpeechItem& utterance);
  bool narrating() const;
};
#define READ_ALOUD_VOICE readaloud::ReadAloudService::instance()
""",
    ALOUD[1]: """\
bool ReadAloudService::enqueue(const SpeechItem& utterance) {
  if (READ_ALOUD.narrating()) return false;  // not while narrate() plays
  const char* clip = "narr_";
  return true;
}
""",
    OUTPUT[0]: """\
// The output of the voice (ReadAloudService) and the narration (ReadAlongService).
class MarkedPcmOutput {
  void stopStream(audiocore::AudioUser user);
};
""",
    OUTPUT[1]: """\
void MarkedPcmOutput::stopStream(const audiocore::AudioUser user) { OUTPUT_LINK.stopStream(user); }
""",
}


def planted(rel, old, new):
    texts = dict(PLANTED)
    assert texts[rel].count(old) == 1, (rel, old)
    texts[rel] = texts[rel].replace(old, new)
    return texts


class PlantedTreeTest(unittest.TestCase):
    def assertOnly(self, number, texts):
        problems = check_files(texts)
        self.assertTrue(problems, "the wrong tree passed")
        self.assertEqual([p for p in problems if not p.startswith(f"({number})")], [], problems)

    def test_correct_tree_passes(self):
        self.assertEqual(check_files(PLANTED), [])

    def test_missing_file_fails(self):
        texts = dict(PLANTED)
        del texts[ALONG[1]]
        self.assertEqual(check_files(texts), [f"{ALONG[1]} is missing"])

    def test_1_read_along_names_the_voice(self):
        cases = {
            "calls the voice": (ALONG[1], "  return READ_ALOUD.generation();\n",
                                "  READ_ALOUD_VOICE.flush();\n  return READ_ALOUD.generation();\n"),
            "uses a voice type": (ALONG[0], "  bool narrated_ = false;\n", "  VoiceId voice;\n"),
            "names the voice class": (ALONG[1], "ReadAlongService::narrate", "ReadAloudService::narrate"),
        }
        for name, change in cases.items():
            with self.subTest(case=name):
                self.assertOnly(1, planted(*change))

    def test_2_read_aloud_names_the_narration(self):
        cases = {
            "calls the narration": (ALOUD[1], "  return true;\n", "  return READ_ALONG.narrate(nullptr, 0) != 0;\n"),
            "uses a narration type": (ALOUD[0], "  bool narrating() const;\n", "  NarrationSpinePtr spine_;\n"),
            "keeps narration state": (ALOUD[1], '  const char* clip = "narr_";\n', "  narr_ = nullptr;\n"),
        }
        for name, change in cases.items():
            with self.subTest(case=name):
                self.assertOnly(2, planted(*change))

    def test_3_output_names_a_feature(self):
        cases = {
            "asks the feature": (OUTPUT[0], "  void stopStream(audiocore::AudioUser user);\n",
                                 "  void stopStream(audiocore::AudioUser user);\n  Feature feature;\n"),
            "calls the session": (OUTPUT[1], "OUTPUT_LINK.stopStream(user);", "READ_ALOUD.stop();"),
            "calls an engine": (OUTPUT[1], "OUTPUT_LINK.stopStream(user);", "READ_ALONG.narrate(nullptr, 0);"),
        }
        for name, change in cases.items():
            with self.subTest(case=name):
                self.assertOnly(3, planted(*change))


class RepositoryTest(unittest.TestCase):
    def test_engines_stay_apart(self):
        problems = check(ROOT)
        self.assertEqual(problems, [], "\n" + "\n".join(problems))


if __name__ == "__main__":
    unittest.main()
