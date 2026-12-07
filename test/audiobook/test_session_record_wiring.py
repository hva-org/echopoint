"""The audio session record is called where it must be. Each check names a call and the code it must follow
or precede, and fails when the call moves to the wrong side or disappears.

(1) restartIntoBook() returns on audiobook::declineRestartForSession() before silentRestartToReader(), inside
    #if CROSSPOINT_AUDIOBOOK.
(2) In setup(), captureSessionAtReset() comes before HalSystem::begin(), which clears the last log lines.
(3) In setup(), reportSessionAtBoot() comes after gpio.begin(), HalSystem::checkPanic(), I18N.setLanguage(),
    trustedtime::init() and the last startDeepSleep(), and before Frontlight.begin().
(4) In setup(), an `else if (sessionReportPending())` branch comes after the routing `if (recoveryFirmwareMode)`
    and before `else if (rebootedFromPanic)`, and opens AudioRestartActivity with replaceActivity().
(5) In loop(), tickSessionRecord() comes before audiobook::tickOutput(), so a Play is recorded before the output
    step can start the amplifier, and before `if (activityManager.requiresExclusiveStorageLoop())`.
(6) In enterDeepSleep(), sessionBeforeSleep() comes after the last audiobook::closeAll(), and before
    Storage.prepareForDeepSleep().
(7) Both AudioOwnerCore constructions in src/audio/AudioOwner.cpp pass sessionHolderChanged last.
(8) In storeRtc(), the copy of the first SESSION_CRC_OFFSET bytes comes before the copy at
    audioSessionRtc + SESSION_CRC_OFFSET, with a compiler fence between them.
(9) sampleSessionNow() is called in AudiobookService::open(), ReadAloudService::finishLoading() and
    ReadAloudService::startNarrationSession().
(10) The AUDIO_FAULT serial command in src/main.cpp, and the definitions of isSessionFault() and
    injectSessionFault(), are inside #ifdef CROSSPOINT_SERIAL_TEST_HOOKS.
(11) closeAll() in src/audio/AudioOwner.cpp calls AUDIOBOOK.close(), and READ_ALOUD.stop() inside
    #if CROSSPOINT_TTS, so every session has ended when check 6's sessionBeforeSleep() runs.
(12) silenceForSleep() in src/audio/AudioOwner.cpp calls AUDIOBOOK.pause(), and READ_ALOUD.stop() inside
    #if CROSSPOINT_TTS, so no session plays through the sleep screen.
(13) Each feature claims the speaker as its own user: ReadAloudService::startTts() claims
    AudioUser::ReadAloud and not ReadAlong, and ReadAloudService::startNarrationSession() claims
    AudioUser::ReadAlong and not ReadAloud (the pairs are in START_CHECKS).
(14) Each of those starts stops an open session before its first AUDIO_OWNER.claim(), so the two features never
    hold the speaker together: it calls READ_ALOUD.closeForStart() (STOP_OPEN_SESSION) before the claim, and
    ReadAloudSession::closeForStart() calls stop() (CLOSE_STOPS).

A function is read from its column-0 definition line to the next column-0 closing brace (or to the end of a
one-line body), so the files must stay clang-formatted. Comments are ignored; string literals are ignored
except in check 10. Preprocessor conditions are tracked line by line: an #else or #elif branch is not inside
the condition, and neither is #ifndef.
"""

from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[2]
MAIN = "src/main.cpp"
OWNER = "src/audio/AudioOwner.cpp"
RECORD = "src/audio/AudioSessionRecord.cpp"
AUDIOBOOK = "src/audio/AudiobookService.cpp"
READ_ALOUD = "src/audio/ReadAloudService.cpp"
NARRATION = "src/audio/ReadAloudNarrationPlayer.cpp"
SESSION = "src/audio/ReadAloudSession.cpp"
FILES = (MAIN, OWNER, RECORD, AUDIOBOOK, READ_ALOUD, NARRATION, SESSION)

# Comments and string or character literals.
_NOISE = re.compile(
    r"//[^\n]*"
    r"|/\*.*?\*/"
    r'|\b(?:u8|u|U|L)?R"([^()\\\s]{0,16})\(.*?\)\1"'
    r'|"(?:\\.|[^"\\\n])*"'
    r"|'(?:\\.|[^'\\\n])*'",
    re.S,
)


def strip(text, keep_strings=False):
    """Comments (and, unless keep_strings, the inside of literals) become spaces. Offsets and lines are kept."""

    def blank(match):
        token = match.group(0)
        if token.startswith("/"):
            return re.sub(r"[^\n]", " ", token)
        if keep_strings:
            return token
        return token[0] + re.sub(r"[^\n]", " ", token[1:-1]) + token[-1]

    return _NOISE.sub(blank, text)


def line_of(text, pos):
    return text.count("\n", 0, pos) + 1


_DIRECTIVE = re.compile(r"\s*#\s*(if|ifdef|ifndef|elif|else|endif)\b(.*)")


def conditions(clean):
    """For each line, the conditionals open around it: (directive, condition, in its first branch)."""
    lines = clean.split("\n")
    frames = []
    result = []
    i = 0
    while i < len(lines):
        if not _DIRECTIVE.match(lines[i]):
            result.append(tuple(frames))
            i += 1
            continue
        text = lines[i].rstrip()
        end = i
        while text.endswith("\\") and end + 1 < len(lines):
            end += 1
            text = text[:-1] + " " + lines[end].strip()
        kind, rest = _DIRECTIVE.match(text).groups()
        result.extend([tuple(frames)] * (end - i + 1))
        if kind in ("if", "ifdef", "ifndef"):
            frames.append((kind, " ".join(rest.split()), True))
        elif kind in ("elif", "else") and frames:
            frames[-1] = (frames[-1][0], frames[-1][1], False)
        elif kind == "endif" and frames:
            frames.pop()
        i = end + 1
    return result


def _defined_guard(name):
    plain = rf"(?:{name}|defined\s*\(\s*{name}\s*\)|defined\s+{name})"

    def guard(kind, condition):
        if kind == "ifdef":
            return condition == name
        return kind == "if" and re.fullmatch(rf"{plain}(?:\s*&&.*)?", condition) is not None

    return guard


AUDIOBOOK_GUARD = _defined_guard("CROSSPOINT_AUDIOBOOK")
TTS_GUARD = _defined_guard("CROSSPOINT_TTS")
HOOKS_GUARD = _defined_guard("CROSSPOINT_SERIAL_TEST_HOOKS")


def inside(clean, pos, guard, frames=None):
    """True when `pos` is in the first branch of a conditional that `guard` accepts."""
    frames = (frames or conditions(clean))[line_of(clean, pos) - 1]
    return any(first and guard(kind, condition) for kind, condition, first in frames)


# Return type words before a defined name: `void `, `static bool `, `const audiocore::ReportScreen& `.
_RETURN_TYPE = re.compile(r"(?:[A-Za-z_][\w:<>,]*\s*[*&]?\s+)+")
_FUNCTION_END = re.compile(r"(?m)^\}[ \t]*$")


def definitions(clean, name):
    """(name offset, body start, body end) of each column-0 definition of `name`, which may be qualified."""
    found = []
    for m in re.finditer(rf"(?m)^([^\n]*?)(?<![\w:]){re.escape(name)}\s*\(", clean):
        if not _RETURN_TYPE.fullmatch(m.group(1)):
            continue
        depth = 0
        pos = m.end() - 1
        while pos < len(clean):
            depth += {"(": 1, ")": -1}.get(clean[pos], 0)
            if depth == 0:
                break
            pos += 1
        after = re.compile(r"[{;]").search(clean, pos)
        if after is None or after.group(0) == ";":
            continue  # a declaration
        start = after.start()
        line_end = clean.find("\n", start)
        line_end = len(clean) if line_end < 0 else line_end
        end = None
        depth = 0
        for p in range(start, line_end):
            depth += {"{": 1, "}": -1}.get(clean[p], 0)
            if depth == 0:
                end = p + 1
                break
        if end is None:
            close = _FUNCTION_END.search(clean, line_end)
            if close is None:
                continue
            end = close.end()
        found.append((m.start() + len(m.group(1)), start, end))
    return found


class Source:
    """One file: comments stripped, with and without string literals."""

    def __init__(self, rel, text):
        self.rel = rel
        self.clean = strip(text)
        self.with_strings = strip(text, keep_strings=True)
        self.frames = conditions(self.clean)

    def inside(self, pos, guard):
        return inside(self.clean, pos, guard, self.frames)

    def body(self, name, check, problems):
        """(start, end) of the one definition of `name`; None after adding a problem."""
        found = definitions(self.clean, name)
        if len(found) != 1:
            problems.append(f"({check}) {self.rel}: {len(found)} definitions of {name}(); expected one")
            return None
        return found[0][1:]

    def find(self, pattern, span):
        return [m.start() for m in re.compile(pattern).finditer(self.clean, *span)]

    def where(self, pos):
        return f"{self.rel}:{line_of(self.clean, pos)}"


def _ordered(src, span, check, function, call, after=(), before=()):
    """Every `call` in `span` follows the last match of each `after` pattern and precedes the first match of
    each `before` pattern. Patterns are (regex, label) pairs."""
    problems = []
    calls = src.find(call[0], span)
    if not calls:
        return [f"({check}) {src.rel}: {function}() does not call {call[1]}"]
    for pattern, label in list(after) + list(before):
        if not src.find(pattern, span):
            problems.append(f"({check}) {src.rel}: {label} is missing from {function}()")
    if problems:
        return problems
    for pattern, label in after:
        last = src.find(pattern, span)[-1]
        problems += [f"({check}) {src.where(c)}: {call[1]} before {label}" for c in calls if c < last]
    for pattern, label in before:
        first = src.find(pattern, span)[0]
        problems += [f"({check}) {src.where(c)}: {call[1]} after {label}" for c in calls if c > first]
    return problems


def _call(name, args=r"\s*"):
    return rf"(?<![\w.>])(?:audiobook::)?{name}\s*\({args}\)"


def check_1(files):
    src = files[MAIN]
    problems = []
    span = src.body("restartIntoBook", 1, problems)
    if span is None:
        return problems
    refusal = (
        rf"\bif\s*\(\s*{_call('declineRestartForSession')}\s*\)\s*(?:\{{\s*)?return\b",
        "if (audiobook::declineRestartForSession()) return",
    )
    problems += _ordered(
        src, span, 1, "restartIntoBook", refusal, before=[(r"\bsilentRestartToReader\s*\(", "silentRestartToReader()")]
    )
    problems += [
        f"(1) {src.where(pos)}: the refusal is outside #if CROSSPOINT_AUDIOBOOK"
        for pos in src.find(refusal[0], span)
        if not src.inside(pos, AUDIOBOOK_GUARD)
    ]
    return problems


def check_2(files):
    src = files[MAIN]
    problems = []
    span = src.body("setup", 2, problems)
    if span is None:
        return problems
    return _ordered(
        src,
        span,
        2,
        "setup",
        (_call("captureSessionAtReset"), "captureSessionAtReset()"),
        before=[(r"\bHalSystem::begin\s*\(\s*\)", "HalSystem::begin()")],
    )


def check_3(files):
    src = files[MAIN]
    problems = []
    span = src.body("setup", 3, problems)
    if span is None:
        return problems
    return _ordered(
        src,
        span,
        3,
        "setup",
        (_call("reportSessionAtBoot", r"[^;]*"), "reportSessionAtBoot()"),
        after=[
            (r"\bgpio\.begin\s*\(\s*\)", "gpio.begin()"),
            (r"\bHalSystem::checkPanic\s*\(\s*\)", "HalSystem::checkPanic()"),
            (r"\bI18N\.setLanguage\s*\(", "I18N.setLanguage()"),
            (r"\btrustedtime::init\s*\(\s*\)", "trustedtime::init()"),
            (r"\bstartDeepSleep\s*\(", "the last startDeepSleep()"),
        ],
        before=[(r"\bFrontlight\.begin\s*\(", "Frontlight.begin()")],
    )


def check_4(files):
    src = files[MAIN]
    problems = []
    span = src.body("setup", 4, problems)
    if span is None:
        return problems
    recovery = src.find(r"\bif\s*\(\s*recoveryFirmwareMode\s*\)", span)
    if not recovery:
        return [f"(4) {src.rel}: if (recoveryFirmwareMode) is missing from setup()"]
    routing = recovery[-1]
    panic = src.find(r"\belse\s+if\s*\(\s*rebootedFromPanic\s*\)", (routing, span[1]))
    if not panic:
        return [f"(4) {src.rel}: else if (rebootedFromPanic) is missing after the routing if (recoveryFirmwareMode)"]
    branch = src.find(rf"\belse\s+if\s*\(\s*{_call('sessionReportPending')}\s*\)", (routing, panic[0]))
    if not branch:
        return [
            (
                f"(4) {src.rel}: no else if (sessionReportPending()) branch between the routing "
                "if (recoveryFirmwareMode) and else if (rebootedFromPanic)"
            )
        ]
    if not src.find(r"\breplaceActivity\s*\([^;]*\bAudioRestartActivity\b", (branch[0], panic[0])):
        return [
            (
                f"(4) {src.where(branch[0])}: the sessionReportPending() branch does not replaceActivity() with an "
                "AudioRestartActivity"
            )
        ]
    return []


def check_5(files):
    src = files[MAIN]
    problems = []
    span = src.body("loop", 5, problems)
    if span is None:
        return problems
    return _ordered(
        src,
        span,
        5,
        "loop",
        (_call("tickSessionRecord", r"[^;]*"), "tickSessionRecord()"),
        before=[
            (r"\baudiobook::tickOutput\s*\(", "audiobook::tickOutput()"),
            (
                r"\bif\s*\(\s*activityManager\.requiresExclusiveStorageLoop\s*\(\s*\)\s*\)",
                "if (activityManager.requiresExclusiveStorageLoop())",
            ),
        ],
    )


def check_6(files):
    src = files[MAIN]
    problems = []
    span = src.body("enterDeepSleep", 6, problems)
    if span is None:
        return problems
    return _ordered(
        src,
        span,
        6,
        "enterDeepSleep",
        (_call("sessionBeforeSleep"), "sessionBeforeSleep()"),
        after=[(_call("closeAll"), "the last audiobook::closeAll()")],
        before=[(r"\bStorage\.prepareForDeepSleep\s*\(\s*\)", "Storage.prepareForDeepSleep()")],
    )


def _arguments(clean, open_paren):
    """The top-level arguments of the call whose `(` is at `open_paren`, and the offset after its `)`."""
    depth = 0
    args = []
    start = open_paren + 1
    for pos in range(open_paren, len(clean)):
        ch = clean[pos]
        if ch in "([{":
            depth += 1
        elif ch in ")]}":
            depth -= 1
            if depth == 0:
                args.append(clean[start:pos].strip())
                return args, pos + 1
        elif ch == "," and depth == 1:
            args.append(clean[start:pos].strip())
            start = pos + 1
    return None, len(clean)


def check_7(files):
    src = files[OWNER]
    problems = []
    constructions = list(re.finditer(r"\bAudioOwnerCore\s+owner\s*\(", src.clean))
    if len(constructions) != 2:
        problems.append(f"(7) {src.rel}: {len(constructions)} AudioOwnerCore owner(...) constructions; expected two")
    for m in constructions:
        args, _ = _arguments(src.clean, m.end() - 1)
        last = " ".join(args[-1].split()) if args else ""
        if not re.fullmatch(r"&?\s*(?:\w+::)*sessionHolderChanged", last):
            problems.append(
                f"(7) {src.where(m.start())}: the last argument is {last or 'missing'}, not sessionHolderChanged"
            )
    return problems


def check_8(files):
    src = files[RECORD]
    problems = []
    span = src.body("storeRtc", 8, problems)
    if span is None:
        return problems
    head = []
    tail = []
    for m in re.compile(r"\bmemcpy\s*\(").finditer(src.clean, *span):
        args, _ = _arguments(src.clean, m.end() - 1)
        if not args or len(args) != 3:
            continue
        target = " ".join(args[0].split())
        if target == "audioSessionRtc" and re.search(r"\bSESSION_CRC_OFFSET$", args[2]):
            head.append(m.start())
        elif re.fullmatch(r"audioSessionRtc\s*\+\s*(?:audiocore::)?SESSION_CRC_OFFSET", target):
            tail.append(m.start())
    if len(head) != 1 or len(tail) != 1:
        return [
            (
                f"(8) {src.rel}: storeRtc() copies the first SESSION_CRC_OFFSET bytes {len(head)} times and the "
                f"checksum {len(tail)} times; expected once each"
            )
        ]
    if head[0] > tail[0]:
        return [f"(8) {src.where(tail[0])}: storeRtc() copies the checksum before the bytes it covers"]
    fence = r"\b(?:atomic_signal_fence|atomic_thread_fence|__sync_synchronize)\s*\("
    if not src.find(fence, (head[0], tail[0])):
        return [f"(8) {src.where(tail[0])}: no compiler fence between the two copies in storeRtc()"]
    return []


def check_9(files):
    problems = []
    for rel, function in (
        (AUDIOBOOK, "AudiobookService::open"),
        (READ_ALOUD, "ReadAloudService::finishLoading"),
        (NARRATION, "ReadAloudService::startNarrationSession"),
    ):
        src = files[rel]
        span = src.body(function, 9, problems)
        if span is not None and not src.find(_call("sampleSessionNow"), span):
            problems.append(f"(9) {rel}: {function}() does not call sampleSessionNow()")
    return problems


def check_10(files):
    main = files[MAIN]
    problems = []
    if not re.search(r'\bstartsWith\s*\(\s*"AUDIO_FAULT\b', main.with_strings):
        problems.append(f'(10) {main.rel}: no cmd.startsWith("AUDIO_FAULT ...") command')
    places = [m.start() for m in re.finditer(r"AUDIO_FAULT", main.with_strings)]
    places += [m.start() for m in re.finditer(r"\b(?:isSessionFault|injectSessionFault)\s*\(", main.clean)]
    problems += [
        f"(10) {main.where(pos)}: the fault hook is outside #ifdef CROSSPOINT_SERIAL_TEST_HOOKS"
        for pos in sorted(places)
        if not main.inside(pos, HOOKS_GUARD)
    ]
    record = files[RECORD]
    for name in ("isSessionFault", "injectSessionFault"):
        found = definitions(record.clean, name)
        if not found:
            problems.append(f"(10) {record.rel}: {name}() is not defined")
        problems += [
            f"(10) {record.where(pos)}: {name}() is defined outside #ifdef CROSSPOINT_SERIAL_TEST_HOOKS"
            for pos, _, _ in found
            if not record.inside(pos, HOOKS_GUARD)
        ]
    return problems


def check_11(files):
    src = files[OWNER]
    problems = []
    span = src.body("closeAll", 11, problems)
    if span is None:
        return problems
    if not src.find(r"\bAUDIOBOOK\.close\s*\(\s*\)", span):
        problems.append(f"(11) {src.rel}: closeAll() does not call AUDIOBOOK.close()")
    stops = [pos for pos in src.find(r"\bREAD_ALOUD\.stop\s*\(\s*\)", span) if src.inside(pos, TTS_GUARD)]
    if not stops:
        problems.append(f"(11) {src.rel}: closeAll() does not call READ_ALOUD.stop() inside #if CROSSPOINT_TTS")
    return problems


def check_12(files):
    src = files[OWNER]
    problems = []
    span = src.body("silenceForSleep", 12, problems)
    if span is None:
        return problems
    if not src.find(r"\bAUDIOBOOK\.pause\s*\(\s*\)", span):
        problems.append(f"(12) {src.rel}: silenceForSleep() does not call AUDIOBOOK.pause()")
    stops = [pos for pos in src.find(r"\bREAD_ALOUD\.stop\s*\(\s*\)", span) if src.inside(pos, TTS_GUARD)]
    if not stops:
        problems.append(f"(12) {src.rel}: silenceForSleep() does not call READ_ALOUD.stop() inside #if CROSSPOINT_TTS")
    return problems


# (file, function, the user it claims for, the other feature's user). Point a row at a moved function here.
START_CHECKS = (
    (READ_ALOUD, "ReadAloudService::startTts", "ReadAloud", "ReadAlong"),
    (NARRATION, "ReadAloudService::startNarrationSession", "ReadAlong", "ReadAloud"),
)
# The call in a start that stops the session that is open.
STOP_OPEN_SESSION = r"\bREAD_ALOUD\.closeForStart\s*\(\s*\)"
# (file, function, the stop it must call): what STOP_OPEN_SESSION calls.
CLOSE_STOPS = (SESSION, "ReadAloudSession::closeForStart", r"\bstop\s*\(\s*\)")


def _claim(user):
    return rf"\bAUDIO_OWNER\.claim\s*\(\s*audiocore::AudioUser::{user}\s*\)"


def check_13(files):
    problems = []
    for rel, function, own, other in START_CHECKS:
        src = files[rel]
        span = src.body(function, 13, problems)
        if span is None:
            continue
        if not src.find(_claim(own), span):
            problems.append(f"(13) {rel}: {function}() does not claim AudioUser::{own}")
        problems += [
            f"(13) {src.where(pos)}: {function}() claims AudioUser::{other}" for pos in src.find(_claim(other), span)
        ]
    return problems


def check_14(files):
    problems = []
    for rel, function, _, _ in START_CHECKS:
        src = files[rel]
        found = definitions(src.clean, function)
        if len(found) != 1:
            continue  # check 13 reports it
        span = found[0][1:]
        claims = src.find(r"\bAUDIO_OWNER\.claim\s*\(", span)
        if not claims:
            continue  # check 13 reports it
        if not any(pos < claims[0] for pos in src.find(STOP_OPEN_SESSION, span)):
            problems.append(f"(14) {src.where(claims[0])}: {function}() does not stop an open session before it claims")
    rel, function, stop = CLOSE_STOPS
    src = files[rel]
    span = src.body(function, 14, problems)
    if span is not None and not src.find(stop, span):
        problems.append(f"(14) {rel}: {function}() does not stop the open session")
    return problems


CHECKS = (
    check_1,
    check_2,
    check_3,
    check_4,
    check_5,
    check_6,
    check_7,
    check_8,
    check_9,
    check_10,
    check_11,
    check_12,
    check_13,
    check_14,
)


def check_files(texts):
    """Every broken rule in `texts` (path -> source); empty when the wiring holds."""
    missing = [rel for rel in FILES if rel not in texts]
    if missing:
        return [f"{rel} is missing" for rel in missing]
    files = {rel: Source(rel, texts[rel]) for rel in FILES}
    problems = []
    for run in CHECKS:
        problems += run(files)
    return problems


def check(root):
    texts = {rel: (root / rel).read_text(encoding="utf-8") for rel in FILES if (root / rel).is_file()}
    return check_files(texts)


# A correct tree, with the nearby code that a careless match would trip over.
PLANTED = {
    MAIN: """\
void silentRestartToReader() { silentRestartTo(SILENT_REBOOT_TARGET_READER, "reader"); }

namespace pageturner {
void restartIntoBook() {
#if CROSSPOINT_AUDIOBOOK
  // A running audio session would end without a word: the page turner stays off instead.
  if (audiobook::declineRestartForSession()) return;
#endif
  silentRestartToReader();
}
const bleturner::Host host{heap, restartIntoBook, notice};
}  // namespace pageturner

void enterDeepSleep(bool fromTimeout = false) {
#if CROSSPOINT_AUDIOBOOK
  audiobook::silenceForSleep();  // closed below
#endif
  activityManager.goToSleep(fromTimeout);
#if CROSSPOINT_AUDIOBOOK
  audiobook::closeAll();
  OUTPUT_LINK.parkForSleep(audiobook::SLEEP_PARK_MS);
  // The card shuts down below and no loop pass follows: write the session's end now.
  audiobook::sessionBeforeSleep();
#endif
  display.deepSleep();
  Storage.prepareForDeepSleep();
  powerManager.startDeepSleep(gpio, wakeOnHeldButton);
}

void setupDisplayAndFonts(bool seamless = false) {
  HalSystem::begin();
}

void setup() {
#if CROSSPOINT_AUDIOBOOK
  // Before HalSystem::begin(), which clears the last log lines after a reset that was not a panic.
  audiobook::captureSessionAtReset();
#endif
  HalSystem::begin();
  const bool rebootedFromPanic = HalSystem::isRebootFromPanic();
  gpio.begin();
  const bool recoveryFirmwareMode = mappedInputManager.isPressed(recoveryButton);
  if (!Storage.begin()) {
    LOG_ERR("MAIN", "SD card initialization failed");
    return;
  }
  HalSystem::checkPanic();
  if (recoveryFirmwareMode) {
    LOG_INF("MAIN", "Recovery firmware mode");
  }
  I18N.setLanguage(static_cast<Language>(SETTINGS.language));
  trustedtime::init();
  switch (wakeupReason) {
    case HalGPIO::WakeupReason::AfterUSBPower:
#if FREEINK_DEVICE_X4PRO || FREEINK_DEVICE_METALIO_EINK4 || \\
    FREEINK_DEVICE_PICCO
      break;
#else
      Storage.prepareForDeepSleep();
      powerManager.startDeepSleep(gpio);
      break;
#endif
    default:
      break;
  }
#if CROSSPOINT_AUDIOBOOK
  audiobook::reportSessionAtBoot(rebootedFromPanic);
#endif
  Frontlight.begin(SETTINGS.frontlightBrightness, SETTINGS.frontlightWarmth, restoreLightOn);
  if (recoveryFirmwareMode) {
    activityManager.replaceActivity(
        std::make_unique<SdFirmwareUpdateActivity>(renderer, mappedInputManager, /*recoveryMode=*/true));
#if CROSSPOINT_AUDIOBOOK
  } else if (audiobook::sessionReportPending()) {
    // A reset cut off a running audio session.
    activityManager.replaceActivity(std::make_unique<AudioRestartActivity>(renderer, mappedInputManager));
#endif
  } else if (rebootedFromPanic) {
    activityManager.goToCrashReport();
  } else {
    activityManager.goHome();
  }
}

void loop() {
  scene.storageBusy = activityManager.requiresExclusiveStorageLoop();
  bool remoteActed = bleturner::tick(scene);
#if CROSSPOINT_AUDIOBOOK
  audiobook::tickSessionRecord(!scene.storageBusy);
  audiobook::tickOutput(!scene.storageBusy);
  AUDIOBOOK.tick();
#endif
  if (activityManager.requiresExclusiveStorageLoop()) {
    activityManager.loop();
    return;
  }
  if (logSerial.available() > 0) {
    String cmd = logSerial.readStringUntil('\\n');
    if (cmd == "SCREENSHOT") {
      logSerial.printf("SCREENSHOT_END\\n");
#ifdef CROSSPOINT_SERIAL_TEST_HOOKS
    } else if (cmd.startsWith("KEY ")) {
      logSerial.print("KEY_OK\\n");
#if CROSSPOINT_AUDIOBOOK
    } else if (cmd.startsWith("AUDIO_FAULT ")) {
      // CMD:AUDIO_FAULT panic|wdt|restart|poweroff|turner
      String kind = cmd.substring(12);
      kind.trim();
      if (kind == "turner") {
        logSerial.print("AUDIO_FAULT_OK\\n");
        pageturner::restartIntoBook();
      } else if (audiobook::isSessionFault(kind.c_str())) {
        logSerial.print("AUDIO_FAULT_OK\\n");
#if CROSSPOINT_SD_LOG
        sdlog::flush();
#endif
        audiobook::injectSessionFault(kind.c_str());
      } else {
        logSerial.print("AUDIO_FAULT_ERR\\n");
      }
#endif
#endif
    }
  }
}
""",
    OWNER: """\
audiocore::AudioOwnerCore& audioOwner() {
#if CROSSPOINT_TTS
  static audiocore::AudioOwnerCore owner(stopAudiobook, stopReadAloud, stopReadAloud, pauseAudiobook, pauseReadAloud,
                                         pauseReadAloud, sessionHolderChanged);
#else
  static audiocore::AudioOwnerCore owner(stopAudiobook, nullptr, nullptr, pauseAudiobook, nullptr, nullptr,
                                         sessionHolderChanged);
#endif
  return owner;
}

void silenceForSleep() {
  AUDIOBOOK.pause();
#if CROSSPOINT_TTS
  READ_ALOUD.stop();
#endif
}

void closeAll() {
  AUDIOBOOK.close();  // saves the position
#if CROSSPOINT_TTS
  READ_ALOUD.stop();  // joins its tasks
#endif
}
""",
    RECORD: """\
#if CROSSPOINT_AUDIOBOOK
RTC_NOINIT_ATTR uint8_t audioSessionRtc[audiocore::SESSION_RECORD_BYTES];

namespace audiobook {
namespace {

void storeRtc(const audiocore::SessionRecord& record) {
  uint8_t bytes[audiocore::SESSION_RECORD_BYTES];
  audiocore::encodeSession(record, bytes);
  // The checksum goes last: a reset part-way leaves a copy that fails it.
  memcpy(audioSessionRtc, bytes, audiocore::SESSION_CRC_OFFSET);
  std::atomic_signal_fence(std::memory_order_seq_cst);
  memcpy(audioSessionRtc + audiocore::SESSION_CRC_OFFSET, bytes + audiocore::SESSION_CRC_OFFSET,
         audiocore::SESSION_RECORD_BYTES - audiocore::SESSION_CRC_OFFSET);
}

}  // namespace

#ifdef CROSSPOINT_SERIAL_TEST_HOOKS
bool isSessionFault(const char* kind) { return strcmp(kind, "panic") == 0 || strcmp(kind, "wdt") == 0; }

void injectSessionFault(const char* kind) {
  if (strcmp(kind, "panic") == 0) {
    *reinterpret_cast<volatile uint32_t*>(static_cast<uintptr_t>(0x4)) = 0;
  }
  esp_restart();
}
#endif

}  // namespace audiobook
#endif
""",
    AUDIOBOOK: """\
bool AudiobookService::open(const std::string& path) {
  AUDIO_OWNER.claim(audiocore::AudioUser::Audiobook);
  const auto refuse = [] {
    AUDIO_OWNER.release(audiocore::AudioUser::Audiobook);
    return false;
  };
  LOG_INF("ABK", "Opened %s", path.c_str());
  audiobook::sampleSessionNow();
  return true;
}

void AudiobookService::close() { saveProgress(); }
""",
    READ_ALOUD: """\
Error ReadAloudService::startTts(const Config& requested) {
  const Error closed = READ_ALOUD.closeForStart();
  if (closed != Error::None) return closed;
  // The audiobook stops first: the two never play together.
  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAloud);
  return Error::None;
}

void ReadAloudService::finishLoading() {
  LOG_INF("TTS", "Memory after load");
  audiobook::sampleSessionNow();
}
""",
    NARRATION: """\
Error ReadAloudService::startNarrationSession(const NarrationConfig& requested) {
  const Error closed = READ_ALOUD.closeForStart();
  if (closed != Error::None) return closed;
  LOG_INF("TTS", "Narration start");
  // The audiobook stops first: the two never play together.
  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAlong);
  audiobook::sampleSessionNow();
  return Error::None;
}
""",
    SESSION: """\
Error ReadAloudSession::closeForStart() {
  if (state_.load() != State::Idle) stop();
  setError(Error::None);
  return Error::None;
}

void ReadAloudSession::stop() {
  outputCause_ = audiocore::OutputCause::None;
}
""",
}


def planted(**changes):
    """PLANTED with (file, old, new) replacements; each `old` must occur exactly once."""
    texts = dict(PLANTED)
    for rel, old, new in changes.values():
        assert texts[rel].count(old) == 1, (rel, old)
        texts[rel] = texts[rel].replace(old, new)
    return texts


class HelperTest(unittest.TestCase):
    def test_strip_keeps_offsets_and_lines(self):
        text = "a /* x\ny */ b // c\n\"d // e\" 'f'\n"
        self.assertEqual(len(strip(text)), len(text))
        self.assertEqual(strip(text).count("\n"), text.count("\n"))
        self.assertNotIn("x", strip(text))
        self.assertIn('"d // e"', strip(text, keep_strings=True))
        self.assertNotIn("d", strip(text).replace("\n", ""))

    def test_conditions_track_branches_and_continuations(self):
        text = (
            "#if CROSSPOINT_AUDIOBOOK\n"  # 1
            "a\n"  # 2
            "#else\n"  # 3
            "b\n"  # 4
            "#endif\n"  # 5
            "#ifndef CROSSPOINT_AUDIOBOOK\n"  # 6
            "c\n"  # 7
            "#endif\n"  # 8
            "#if X || \\\n"  # 9
            "    CROSSPOINT_AUDIOBOOK\n"  # 10
            "d\n"  # 11
            "#elif CROSSPOINT_AUDIOBOOK\n"  # 12
            "e\n"  # 13
            "#endif\n"  # 14
            "#if defined(CROSSPOINT_AUDIOBOOK) && Y\n"  # 15
            "#ifdef CROSSPOINT_SERIAL_TEST_HOOKS\n"  # 16
            "f\n"  # 17
            "#endif\n"  # 18
            "#endif\n"  # 19
        )
        lines = text.split("\n")

        def at(line):
            return sum(len(x) + 1 for x in lines[: line - 1])

        expected = {2: True, 4: False, 7: False, 11: False, 13: False, 17: True}
        for line, want in expected.items():
            with self.subTest(line=line):
                self.assertEqual(inside(text, at(line), AUDIOBOOK_GUARD), want)
        self.assertTrue(inside(text, at(17), HOOKS_GUARD))
        self.assertFalse(inside(text, at(2), HOOKS_GUARD))

    def test_definitions_skip_calls_declarations_and_qualified_names(self):
        text = (
            "void restartIntoBook();\n"
            "const Host host{heap, restartIntoBook};\n"
            "void other() {\n"
            "  pageturner::restartIntoBook();\n"
            "  restartIntoBook();\n"
            "}\n"
            "void Turner::restartIntoBook() {}\n"
            "void restartIntoBook() { silentRestartToReader(); }\n"
        )
        found = definitions(text, "restartIntoBook")
        self.assertEqual(len(found), 1)
        start, end = found[0][1:]
        self.assertEqual(text[start:end], "{ silentRestartToReader(); }")

    def test_definition_body_ends_at_the_column_0_brace(self):
        text = (
            "bool AudiobookService::open(const std::string& path,\n"
            "                            bool autoPlay) {\n"
            "  const auto refuse = [] {\n"
            "    return false;\n"
            "  };\n"
            "#if X\n"
            "  if (a) {\n"
            "#else\n"
            "  if (b) {\n"
            "#endif\n"
            "  }\n"
            "}\n"
            "void AudiobookService::close() {\n"
            "}\n"
        )
        found = definitions(text, "AudiobookService::open")
        self.assertEqual(len(found), 1)
        start, end = found[0][1:]
        self.assertTrue(text[start:end].endswith("  }\n}"))
        self.assertNotIn("close", text[start:end])


class PlantedTreeTest(unittest.TestCase):
    def assertOnly(self, check_number, texts):
        problems = check_files(texts)
        self.assertTrue(problems, "the wrong tree passed")
        tag = f"({check_number})"
        self.assertEqual([p for p in problems if not p.startswith(tag)], [], problems)

    def assertEachOnly(self, check_number, cases):
        for name, change in cases.items():
            with self.subTest(case=name):
                self.assertOnly(check_number, planted(change=change))

    def test_correct_tree_passes(self):
        self.assertEqual(check_files(PLANTED), [])

    def test_missing_file_fails(self):
        texts = dict(PLANTED)
        del texts[RECORD]
        self.assertEqual(check_files(texts), [f"{RECORD} is missing"])

    def test_1_refusal_before_the_restart(self):
        guard = "  if (audiobook::declineRestartForSession()) return;\n"
        self.assertEachOnly(
            1,
            {
                "after": (
                    MAIN,
                    "#if CROSSPOINT_AUDIOBOOK\n  // A running audio session would end without a word: the page turner "
                    "stays off instead.\n" + guard + "#endif\n  silentRestartToReader();\n",
                    "  silentRestartToReader();\n#if CROSSPOINT_AUDIOBOOK\n" + guard + "#endif\n",
                ),
                "missing": (MAIN, guard, ""),
                "result ignored": (MAIN, guard, "  audiobook::declineRestartForSession();\n"),
                "under #ifndef": (
                    MAIN,
                    "void restartIntoBook() {\n#if CROSSPOINT_AUDIOBOOK\n",
                    "void restartIntoBook() {\n#ifndef CROSSPOINT_AUDIOBOOK\n",
                ),
                "under another flag": (
                    MAIN,
                    "void restartIntoBook() {\n#if CROSSPOINT_AUDIOBOOK\n",
                    "void restartIntoBook() {\n#if CROSSPOINT_TTS\n",
                ),
                "no restart left": (MAIN, "#endif\n  silentRestartToReader();\n}", "#endif\n}"),
            },
        )

    def test_2_capture_before_the_log_ring_clears(self):
        capture = "  audiobook::captureSessionAtReset();\n#endif\n  HalSystem::begin();\n"
        self.assertEachOnly(
            2,
            {
                "after": (MAIN, capture, "#endif\n  HalSystem::begin();\n  audiobook::captureSessionAtReset();\n"),
                "missing": (MAIN, capture, "#endif\n  HalSystem::begin();\n"),
            },
        )

    def test_3_report_after_the_boot_steps(self):
        report = "#if CROSSPOINT_AUDIOBOOK\n  audiobook::reportSessionAtBoot(rebootedFromPanic);\n#endif\n"
        frontlight = "  Frontlight.begin(SETTINGS.frontlightBrightness, SETTINGS.frontlightWarmth, restoreLightOn);\n"
        self.assertEachOnly(
            3,
            {
                "before trustedtime::init()": (
                    MAIN,
                    "  trustedtime::init();\n",
                    "  audiobook::reportSessionAtBoot(rebootedFromPanic);\n  trustedtime::init();\n",
                ),
                "before the wake decision sleeps": (
                    MAIN,
                    "  switch (wakeupReason) {\n",
                    "  audiobook::reportSessionAtBoot(rebootedFromPanic);\n  switch (wakeupReason) {\n",
                ),
                "after Frontlight.begin()": (MAIN, report + frontlight, frontlight + report),
                "missing": (MAIN, report, ""),
            },
        )
        self.assertOnly(
            3,
            planted(
                move=(MAIN, report, ""),
                add=(MAIN, "  if (!Storage.begin()) {\n", report + "  if (!Storage.begin()) {\n"),
            ),
        )

    def test_4_report_screen_routed_between_recovery_and_panic(self):
        branch = (
            "#if CROSSPOINT_AUDIOBOOK\n"
            "  } else if (audiobook::sessionReportPending()) {\n"
            "    // A reset cut off a running audio session.\n"
            "    activityManager.replaceActivity(std::make_unique<AudioRestartActivity>(renderer, "
            "mappedInputManager));\n"
            "#endif\n"
        )
        panic = "  } else if (rebootedFromPanic) {\n    activityManager.goToCrashReport();\n"
        self.assertEachOnly(
            4,
            {
                "missing": (MAIN, branch, ""),
                "after the panic branch": (MAIN, branch + panic, panic + branch),
                "pushed, not replaced": (
                    MAIN,
                    "activityManager.replaceActivity(std::make_unique<AudioRestartActivity>",
                    "activityManager.pushActivity(std::make_unique<AudioRestartActivity>",
                ),
                "another screen": (MAIN, "std::make_unique<AudioRestartActivity>", "std::make_unique<HomeActivity>"),
            },
        )

    def test_5_tick_before_the_output_step_and_the_exclusive_storage_return(self):
        tick = "  audiobook::tickSessionRecord(!scene.storageBusy);\n"
        output = "  audiobook::tickOutput(!scene.storageBusy);\n"
        storage = "  if (activityManager.requiresExclusiveStorageLoop()) {\n"
        self.assertEachOnly(
            5,
            {
                "missing": (MAIN, tick, ""),
                "after the output step": (MAIN, tick + output, output + tick),
                "after": (MAIN, tick + output + "  AUDIOBOOK.tick();\n#endif\n" + storage,
                          output + "  AUDIOBOOK.tick();\n#endif\n" + storage + tick),
            },
        )

    def test_6_sleep_step_after_the_stops(self):
        step = "  audiobook::sessionBeforeSleep();\n"
        self.assertEachOnly(
            6,
            {
                "missing": (MAIN, step, ""),
                "before the close": (
                    MAIN,
                    "  activityManager.goToSleep(fromTimeout);\n",
                    "  activityManager.goToSleep(fromTimeout);\n" + step,
                ),
                "after the card stops": (
                    MAIN,
                    "  Storage.prepareForDeepSleep();\n  powerManager.startDeepSleep(gpio, wakeOnHeldButton);\n",
                    "  Storage.prepareForDeepSleep();\n"
                    + step
                    + "  powerManager.startDeepSleep(gpio, wakeOnHeldButton);\n",
                ),
            },
        )
        texts = planted(
            move=(MAIN, step, ""),
            add=(MAIN, "  audiobook::closeAll();\n", step + "  audiobook::closeAll();\n"),
        )
        self.assertOnly(6, texts)

    def test_7_both_owners_observed(self):
        plain = "nullptr, nullptr, pauseAudiobook, nullptr, nullptr,\n" + " " * 41 + "sessionHolderChanged);\n"
        self.assertEachOnly(
            7,
            {
                "TTS without": (OWNER, "pauseReadAloud, sessionHolderChanged);", "pauseReadAloud);"),
                "not last": (
                    OWNER,
                    plain,
                    "sessionHolderChanged, nullptr, pauseAudiobook, nullptr, nullptr,\n" + " " * 41 + "nullptr);\n",
                ),
                "one construction": (
                    OWNER,
                    "#else\n  static audiocore::AudioOwnerCore owner(stopAudiobook, " + plain,
                    "#else\n",
                ),
            },
        )

    def test_8_checksum_copied_last(self):
        head = "  memcpy(audioSessionRtc, bytes, audiocore::SESSION_CRC_OFFSET);\n"
        fence = "  std::atomic_signal_fence(std::memory_order_seq_cst);\n"
        tail = (
            "  memcpy(audioSessionRtc + audiocore::SESSION_CRC_OFFSET, bytes + audiocore::SESSION_CRC_OFFSET,\n"
            "         audiocore::SESSION_RECORD_BYTES - audiocore::SESSION_CRC_OFFSET);\n"
        )
        self.assertEachOnly(
            8,
            {
                "swapped": (RECORD, head + fence + tail, tail + fence + head),
                "no fence": (RECORD, fence, ""),
                "one copy": (
                    RECORD,
                    head + fence + tail,
                    "  memcpy(audioSessionRtc, bytes, audiocore::SESSION_RECORD_BYTES);\n",
                ),
            },
        )

    def test_9_samples_at_each_start(self):
        sample = "  audiobook::sampleSessionNow();\n"
        self.assertEachOnly(
            9,
            {
                "audiobook": (AUDIOBOOK, sample, ""),
                "read aloud": (READ_ALOUD, sample, ""),
                "narration": (NARRATION, sample, ""),
            },
        )
        self.assertOnly(
            9,
            planted(
                move=(AUDIOBOOK, sample, ""),
                add=(AUDIOBOOK, "{ saveProgress(); }", "{\n  saveProgress();\n" + sample + "}"),
            ),
        )

    def test_10_fault_hook_only_in_test_builds(self):
        self.assertEachOnly(
            10,
            {
                "command after the hooks block": (
                    MAIN,
                    "#endif\n#endif\n    }\n",
                    (
                        '#endif\n#endif\n    } else if (cmd.startsWith("AUDIO_FAULT ")) {\n'
                        '      audiobook::injectSessionFault("panic");\n    }\n'
                    ),
                ),
                "in the #else branch": (
                    MAIN,
                    '#if CROSSPOINT_AUDIOBOOK\n    } else if (cmd.startsWith("AUDIO_FAULT ")) {',
                    '#else\n#if CROSSPOINT_AUDIOBOOK\n    } else if (cmd.startsWith("AUDIO_FAULT ")) {',
                ),
                "no command": (MAIN, 'cmd.startsWith("AUDIO_FAULT ")', 'cmd.startsWith("FAULT ")'),
            },
        )
        texts = planted(
            open=(RECORD, "#ifdef CROSSPOINT_SERIAL_TEST_HOOKS\nbool", "bool"),
            close=(RECORD, "  esp_restart();\n}\n#endif\n", "  esp_restart();\n}\n"),
        )
        self.assertOnly(10, texts)


    def test_11_close_all_ends_both_features(self):
        self.assertEachOnly(
            11,
            {
                "no audiobook close": (OWNER, "  AUDIOBOOK.close();  // saves the position\n", ""),
                # The stop in silenceForSleep() does not stand in for this one.
                "no read-aloud stop": (
                    OWNER,
                    "#if CROSSPOINT_TTS\n  READ_ALOUD.stop();  // joins its tasks\n#endif\n",
                    "",
                ),
                "stop outside the TTS guard": (
                    OWNER,
                    "#if CROSSPOINT_TTS\n  READ_ALOUD.stop();  // joins its tasks\n#endif\n",
                    "  READ_ALOUD.stop();  // joins its tasks\n",
                ),
                "missing": (OWNER, "void closeAll() {", "void closeEverything() {"),
            },
        )

    def test_12_sleep_silences_both_features(self):
        guarded_stop = "#if CROSSPOINT_TTS\n  READ_ALOUD.stop();\n#endif\n}\n\nvoid closeAll"
        self.assertEachOnly(
            12,
            {
                "no audiobook pause": (OWNER, "  AUDIOBOOK.pause();\n", ""),
                # The stop in closeAll() does not stand in for this one.
                "no read-aloud stop": (OWNER, guarded_stop, "}\n\nvoid closeAll"),
                "stop outside the TTS guard": (OWNER, guarded_stop, "  READ_ALOUD.stop();\n}\n\nvoid closeAll"),
                "missing": (OWNER, "void silenceForSleep() {", "void silenceEverything() {"),
            },
        )

    def test_13_each_start_claims_its_own_user(self):
        voice = "  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAloud);\n"
        narration = "  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAlong);\n"
        self.assertEachOnly(
            13,
            {
                "voice start claims nothing": (READ_ALOUD, voice, ""),
                "narration start claims nothing": (NARRATION, narration, ""),
                "voice start claims the narration user": (READ_ALOUD, voice, narration),
                "narration start claims the voice user": (NARRATION, narration, voice),
                "voice start claims both": (READ_ALOUD, voice, voice + narration),
                "voice start missing": (READ_ALOUD, "ReadAloudService::startTts(", "ReadAloudService::startVoice("),
            },
        )

    def test_14_each_start_stops_the_open_session_before_it_claims(self):
        close = "  const Error closed = READ_ALOUD.closeForStart();\n  if (closed != Error::None) return closed;\n"
        why = "  // The audiobook stops first: the two never play together.\n"
        voice = "  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAloud);\n"
        narration = "  AUDIO_OWNER.claim(audiocore::AudioUser::ReadAlong);\n"
        log = '  LOG_INF("TTS", "Narration start");\n'
        stop = "  if (state_.load() != State::Idle) stop();\n"
        self.assertEachOnly(
            14,
            {
                "voice start without the close": (READ_ALOUD, close, ""),
                "narration start without the close": (NARRATION, close, ""),
                "voice close after the claim": (READ_ALOUD, close + why + voice, why + voice + close),
                "narration close after the claim": (
                    NARRATION,
                    close + log + why + narration,
                    log + why + narration + close,
                ),
                "the close does not stop": (SESSION, stop, ""),
                "the close pauses instead": (SESSION, stop, "  if (state_.load() != State::Idle) pause();\n"),
                "the close is missing": (SESSION, "ReadAloudSession::closeForStart(", "ReadAloudSession::closeAll("),
            },
        )


class RepositoryTest(unittest.TestCase):
    def test_session_record_is_wired(self):
        problems = check(ROOT)
        self.assertEqual(problems, [], "\n" + "\n".join(problems))


if __name__ == "__main__":
    unittest.main()
