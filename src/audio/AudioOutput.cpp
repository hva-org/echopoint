#include "AudioOutput.h"

#if CROSSPOINT_AUDIOBOOK

#include <Arduino.h>
#include <I18n.h>
#include <Logging.h>
#include <Utf8.h>
#include <esp_heap_caps.h>

#include <cstdio>
#include <cstring>

#include "AudioOwner.h"
#include "AudiobookService.h"
#include "CrossPointSettings.h"
#include "I18nKeys.h"
#if ECHOPOINT_USB_DAC
#include "UsbDacHost.h"
#endif

#if ECHOPOINT_USB_DAC && !HAL_AUDIO_USB_DAC
#error "ECHOPOINT_USB_DAC is for the Metalio E-Ink 4 Plus only"
#endif

namespace audiobook {

using audiocore::Action;
using audiocore::AudioUser;
using audiocore::CmdResult;
using audiocore::LinkState;
using audiocore::ModuleFacts;
using audiocore::ModuleLink;
using audiocore::OutputCause;
using audiocore::OutputKind;
using audiocore::OutputPolicy;
using audiocore::OutputPoll;
using audiocore::PairPhase;
using audiocore::ProbeResult;
using audiocore::RequestKind;
using audiocore::Verdict;

static_assert(OutputPolicy::CONNECT_MS == metalio_bt::CONNECT_TIMEOUT_MS,
              "the policy's connect guard follows the module's own connect timeout");
// The search guard starts when AT+INQUIRING goes out, after the mode gap, the role delay and the mode wait.
static_assert(OutputPolicy::RESTORE_FREE_MS >= metalio_bt::MODE_GAP_MS + metalio_bt::ROLE_TO_MODE_DELAY_MS +
                                                   metalio_bt::SCAN_MODE_WAIT_MS + metalio_bt::SCAN_TIMEOUT_MS,
              "Restoring outwaits a search that never reports its end");
static_assert(SLEEP_PARK_MS >= metalio_bt::MODE_GAP_MS + metalio_bt::ROLE_TO_MODE_DELAY_MS + 200,
              "the park budget covers a mode gap and the speaker pair");
static_assert(SLEEP_PARK_CONNECT_MS >= 2 * (metalio_bt::MODE_GAP_MS + metalio_bt::ROLE_TO_MODE_DELAY_MS) + 200,
              "after a cut connect, the park budget covers the mode gap and the speaker pair twice");

namespace {

constexpr uint32_t TEST_TONE_MS = 1000;
// Short texts keep at most this many bytes of a name.
constexpr int SHORT_NAME_BYTES = 12;
// The I2S channel's DMA ring: 6 descriptors x 240 frames x 8 B = 11,520 B.
constexpr unsigned CHANNEL_DMA_KB = 12;
// The same ring in bytes: what USB-C mode frees when the channel is allocated.
[[maybe_unused]] constexpr uint32_t CHANNEL_DMA_BYTES = 6 * 240 * 8;
constexpr char RESTORE_BUSY[] = "restore: module still busy";

[[maybe_unused]] constexpr const char* STATE_NAMES[] = {"Closed",     "Idle",   "WaitGap",  "Switching",
                                                        "Connecting", "Linked", "Checking", "Ready",
                                                        "Lost",       "Failed", "Pairing",  "Restoring"};
static_assert(sizeof(STATE_NAMES) / sizeof(STATE_NAMES[0]) == static_cast<size_t>(LinkState::Restoring) + 1,
              "one name per LinkState");

// The USB-C causes are named only in builds that have the output; other builds never see them.
[[maybe_unused]] constexpr const char* CAUSE_NAMES[] = {
    "None",
    "NoBus",
    "NoHeadset",
    "HeadphonesOff",
    "HeadsetNotFound",
    "NoAnswer",
    "ModuleSilent",
    "NoClock",
    "NoDmaMemory",
    "AmpFailed",
    "WriterBusy",
    "ModuleBusy",
    "HeadphonesLost",
    "OutputStalled",
    "OutputChanged",
    "SpeakerReset",
    "Pairing",
#if ECHOPOINT_USB_DAC
    "UsbDacNotFound",
    "UsbDacUnsupported",
    "UsbPortPowered",
    "UsbDacLost",
    "UsbRestartNeeded",
    "UsbNoMemory",
#endif
};
constexpr size_t CAUSE_COUNT = sizeof(CAUSE_NAMES) / sizeof(CAUSE_NAMES[0]);
[[maybe_unused]] constexpr const char* PROBE_NAMES[] = {"Ok", "NoClock", "NoChannel", "WriterBusy"};
static_assert(sizeof(PROBE_NAMES) / sizeof(PROBE_NAMES[0]) == static_cast<size_t>(ProbeResult::WriterBusy) + 1,
              "one name per ProbeResult");
static_assert(CAUSE_COUNT ==
                  static_cast<size_t>(audiocore::HAS_USB_DAC ? OutputCause::UsbNoMemory : OutputCause::Pairing) + 1,
              "one name per OutputCause");

CmdResult toResult(const HalAudio::Cmd cmd) {
  switch (cmd) {
    case HalAudio::Cmd::Queued:
      return CmdResult::Queued;
    case HalAudio::Cmd::NotNeeded:
      return CmdResult::NotNeeded;
    case HalAudio::Cmd::Refused:
      break;
  }
  return CmdResult::Refused;
}

// Two commands as one result: Refused if either was refused, else Queued if either was queued.
CmdResult combine(const HalAudio::Cmd first, const HalAudio::Cmd second) {
  const CmdResult a = toResult(first);
  const CmdResult b = toResult(second);
  if (a == CmdResult::Refused || b == CmdResult::Refused) return CmdResult::Refused;
  if (a == CmdResult::Queued || b == CmdResult::Queued) return CmdResult::Queued;
  return CmdResult::NotNeeded;
}

ProbeResult toProbe(const HalAudio::Probe probe) {
  switch (probe) {
    case HalAudio::Probe::Ok:
      return ProbeResult::Ok;
    case HalAudio::Probe::NoChannel:
      return ProbeResult::NoChannel;
    case HalAudio::Probe::WriterBusy:
      return ProbeResult::WriterBusy;
    case HalAudio::Probe::NoClock:
      break;
  }
  return ProbeResult::NoClock;
}

OutputKind toKind(const HalAudio::Output output) {
  switch (output) {
    case HalAudio::Output::Speaker:
      return OutputKind::Speaker;
    case HalAudio::Output::Headphones:
      return OutputKind::Bluetooth;
    case HalAudio::Output::UsbDac:
      return OutputKind::UsbDac;
  }
  return OutputKind::Speaker;
}

ModuleLink toModuleLink(const HalAudio::Link link) {
  switch (link) {
    case HalAudio::Link::Scanning:
      return ModuleLink::Scanning;
    case HalAudio::Link::Connecting:
      return ModuleLink::Connecting;
    case HalAudio::Link::Connected:
      return ModuleLink::Connected;
    case HalAudio::Link::Failed:
      return ModuleLink::Failed;
    case HalAudio::Link::None:
      break;
  }
  return ModuleLink::None;
}

audiocore::LinkEnd toLinkEnd(const HalAudio::LinkEnd end) {
  switch (end) {
    case HalAudio::LinkEnd::Timeout:
      return audiocore::LinkEnd::Timeout;
    case HalAudio::LinkEnd::NoReply:
      return audiocore::LinkEnd::NoReply;
    case HalAudio::LinkEnd::None:
      break;
  }
  return audiocore::LinkEnd::None;
}

#if ECHOPOINT_USB_DAC
OutputCause usbFailCause(const HalAudio::UsbFail fail) {
  switch (fail) {
    case HalAudio::UsbFail::Unsupported:
      return OutputCause::UsbDacUnsupported;
    case HalAudio::UsbFail::PortPowered:
      return OutputCause::UsbPortPowered;
    case HalAudio::UsbFail::RestartNeeded:
      return OutputCause::UsbRestartNeeded;
    case HalAudio::UsbFail::NoMemory:
      return OutputCause::UsbNoMemory;
    case HalAudio::UsbFail::None:
      break;
  }
  return OutputCause::None;
}

// A stream or tone that USB-C could not carry: a session that streams again has stopped taking audio; else
// the session's own failure, else no device.
OutputCause usbNotReadyCause() {
  if (halAudio.usbStage() == HalAudio::UsbStage::Streaming) return OutputCause::OutputStalled;
  const OutputCause failed =
      halAudio.usbStage() == HalAudio::UsbStage::Failed ? usbFailCause(halAudio.usbFail()) : OutputCause::None;
  return failed != OutputCause::None ? failed : OutputCause::UsbDacNotFound;
}
#endif

OutputCause toneCause(const HalAudio::Tone tone) {
  switch (tone) {
    case HalAudio::Tone::Played:
      return OutputCause::None;
    case HalAudio::Tone::NoClock:
      return OutputCause::NoClock;
    case HalAudio::Tone::NoDmaMemory:
      return OutputCause::NoDmaMemory;
    case HalAudio::Tone::AmpFailed:
      return OutputCause::AmpFailed;
    case HalAudio::Tone::UsbNotReady:
#if ECHOPOINT_USB_DAC
      return usbNotReadyCause();
#endif
    case HalAudio::Tone::WriterBusy:
      break;
  }
  return OutputCause::WriterBusy;
}

OutputCause toCause(const HalAudio::StreamStart start) {
  switch (start) {
    case HalAudio::StreamStart::Ok:
      return OutputCause::None;
    case HalAudio::StreamStart::NoDmaMemory:
      return OutputCause::NoDmaMemory;
    case HalAudio::StreamStart::AmpFailed:
      return OutputCause::AmpFailed;
    case HalAudio::StreamStart::UsbNotReady:
#if ECHOPOINT_USB_DAC
      return usbNotReadyCause();
#endif
    case HalAudio::StreamStart::WriterBusy:
      break;
  }
  return OutputCause::WriterBusy;
}

// snprintf's result as the length actually written into a buffer of `cap` bytes.
size_t written(const int length, const size_t cap) {
  if (length <= 0 || cap == 0) return 0;
  return static_cast<size_t>(length) < cap ? static_cast<size_t>(length) : cap - 1;
}

size_t copyText(char* out, const size_t cap, const char* text) { return written(snprintf(out, cap, "%s", text), cap); }

// Short forms keep at most SHORT_NAME_BYTES of a name, cut on a UTF-8 boundary and without trailing spaces.
void fitName(const char* name, const TextForm form, char* out, const size_t cap) {
  int keep = static_cast<int>(strlen(name));
  if (form == TextForm::Short && keep > SHORT_NAME_BYTES) {
    keep = utf8SafeTruncateBuffer(name, SHORT_NAME_BYTES);
    while (keep > 0 && name[keep - 1] == ' ') keep--;
  }
  snprintf(out, cap, "%.*s", keep, name);
}

#if ECHOPOINT_USB_DAC
// The USB-C causes; the other causes never reach it.
const char* usbCauseText(const OutputCause cause, const bool brief) {
  const auto text = [brief](const StrId shortId, const StrId longId) { return I18N.get(brief ? shortId : longId); };
  switch (cause) {
    case OutputCause::UsbDacNotFound:
      return text(StrId::STR_USB_DAC_NOT_FOUND_SHORT, StrId::STR_USB_DAC_NOT_FOUND);
    case OutputCause::UsbDacUnsupported:
      return text(StrId::STR_USB_DAC_UNSUPPORTED_SHORT, StrId::STR_USB_DAC_UNSUPPORTED);
    case OutputCause::UsbPortPowered:
      return text(StrId::STR_USB_DAC_POWERED_SHORT, StrId::STR_USB_DAC_POWERED);
    case OutputCause::UsbDacLost:
      return text(StrId::STR_USB_DAC_LOST_SHORT, StrId::STR_USB_DAC_LOST);
    case OutputCause::UsbRestartNeeded:
      return text(StrId::STR_USB_DAC_RESTART_SHORT, StrId::STR_USB_DAC_RESTART);
    case OutputCause::UsbNoMemory:
      return text(StrId::STR_USB_DAC_NO_MEMORY_SHORT, StrId::STR_USB_DAC_NO_MEMORY);
    default:
      break;
  }
  return tr(STR_AUDIOBOOK_START_FAILED);
}

bool isUsbCause(const OutputCause cause) {
  return cause >= OutputCause::UsbDacNotFound && cause <= OutputCause::UsbNoMemory;
}
#endif

const char* headsetName() {
  const char* name = SETTINGS.audio.headsetName;
  return name[0] != '\0' ? name : tr(STR_AUDIOBOOK_HEADPHONES);
}

// At boot the module is set to the speaker. After a search it returns to the speaker (Speaker chosen) or
// only waits (Bluetooth or USB-C chosen). USB-C parks the module in speaker mode too, but no sound comes from
// the speaker, so its text says the module is waited for.
const char* restoringText(const PairPhase phase, const OutputKind chosen) {
  if (phase == PairPhase::None) return tr(STR_AUDIOBOOK_OUT_SPEAKER_MODE);
  switch (chosen) {
    case OutputKind::Speaker:
      return tr(STR_AUDIOBOOK_OUT_RETURNING);
    case OutputKind::UsbDac:
    case OutputKind::Bluetooth:
      return tr(STR_AUDIOBOOK_OUT_WAIT_MODULE);
  }
  return tr(STR_AUDIOBOOK_OUT_RETURNING);
}

// Whether a mode switch is the headset's: from the last command, or the chosen output before one.
bool headsetSwitch(const Action last, const OutputKind chosen) {
  switch (last) {
    case Action::SpeakerMode:
    case Action::RenewSpeaker:
      return false;
    case Action::ConnectSaved:
    case Action::Relink:
      return true;
    default:
      break;
  }
  switch (chosen) {
    case OutputKind::Speaker:
    case OutputKind::UsbDac:
      return false;
    case OutputKind::Bluetooth:
      return true;
  }
  return false;
}

}  // namespace

OutputLink& OutputLink::instance() {
  static OutputLink link;
  return link;
}

void OutputLink::tick(const bool storageFree) {
  halAudio.poll();
  const uint32_t now = millis();
#if ECHOPOINT_USB_DAC
  tickUsbIdle(now);
#endif
  const bool wasRestoring = policy_.state() == LinkState::Restoring;
  const Action action = policy_.tick(choice(), facts(), now);
  // With Bluetooth chosen Restoring sends no command, so ending it while the module is busy means it
  // stopped waiting for the search or pick.
  if (wasRestoring && policy_.state() != LinkState::Restoring && chosen() == OutputKind::Bluetooth &&
      halAudio.isBusy()) {
    halAudio.note(RESTORE_BUSY);
  }
  logChange(now);
  if (action == Action::None) return;
  perform(action, now, storageFree);
  logChange(now);
}

bool OutputLink::open() { return halAudio.begin(); }

OutputPoll OutputLink::request(const AudioUser user, const RequestKind kind) {
  if (user == AudioUser::None || AUDIO_OWNER.holder() != user) {
    LOG_ERR("OUT", "Request by feature %u refused: it does not hold the speaker", static_cast<unsigned>(user));
    OutputPoll refused;
    refused.verdict = Verdict::Refused;
    refused.cause = OutputCause::ModuleBusy;
    refused.state = policy_.state();
    return refused;
  }
  const uint32_t now = millis();
  const OutputPoll poll = requestPolicy(user, kind, now);
  logChange(now);
  return poll;
}

OutputPoll OutputLink::poll(const AudioUser user) const { return policy_.poll(user, millis()); }

OutputCause OutputLink::refusalAtOnce() const { return OutputPolicy::refusalAtOnce(choice()); }

void OutputLink::cancel(const AudioUser user) {
  const uint32_t now = millis();
  policy_.cancel(user, now);
  logChange(now);
}

OutputCause OutputLink::startStream(const AudioUser user) {
  if (user == AudioUser::None || AUDIO_OWNER.holder() != user) {
    LOG_ERR("OUT", "Stream by feature %u refused: it does not hold the speaker", static_cast<unsigned>(user));
    return OutputCause::ModuleBusy;
  }
  const uint32_t now = millis();
  if (!policy_.leaseHeld() || policy_.requester() != user) {
    const OutputPoll poll = policy_.poll(user, now);
    LOG_ERR("OUT", "Stream by feature %u refused: no output lease", static_cast<unsigned>(user));
    return poll.cause != OutputCause::None ? poll.cause : OutputCause::ModuleBusy;
  }
  const OutputCause cause = toCause(halAudio.startStream());
  if (cause == OutputCause::None) {
    streamUser_ = user;
    // Debug builds: the DMA memory left with the channel up, for memory budgeting.
    LOG_DBG("OUT", "Stream start for feature %u: %lu ms; DMA free %u largest %u", static_cast<unsigned>(user),
            static_cast<unsigned long>(millis() - now),
            static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)),
            static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL)));
    return cause;
  }
  if (cause == OutputCause::NoDmaMemory) noteDma();
  policy_.onStreamFailed(cause, now);
  logChange(now);
  return cause;
}

void OutputLink::stopStream(const AudioUser user) {
  if (user == AudioUser::None || streamUser_ != user) {
    if (streamUser_ != AudioUser::None) {
      LOG_ERR("OUT", "Stream stop by feature %u ignored: feature %u streams", static_cast<unsigned>(user),
              static_cast<unsigned>(streamUser_));
    }
    return;
  }
  const uint32_t now = millis();
  halAudio.stopStream();
  streamUser_ = AudioUser::None;
  policy_.onStreamStopped(now);
  logChange(now);
}

OutputCause OutputLink::holdChannel(const AudioUser user) {
  if (user == AudioUser::None || AUDIO_OWNER.holder() != user) {
    LOG_ERR("OUT", "Channel for feature %u refused: it does not hold the speaker", static_cast<unsigned>(user));
    return OutputCause::ModuleBusy;
  }
  if (!halAudio.isOpen()) return OutputCause::NoBus;
  if (!halAudio.holdChannel()) {
    noteDma();
    return OutputCause::NoDmaMemory;
  }
  channelUser_ = user;
  return OutputCause::None;
}

void OutputLink::releaseChannel(const AudioUser user) {
  if (user == AudioUser::None || channelUser_ != user) {
    if (channelUser_ != AudioUser::None) {
      LOG_ERR("OUT", "Channel release by feature %u ignored: feature %u holds it", static_cast<unsigned>(user),
              static_cast<unsigned>(channelUser_));
    }
    return;
  }
  halAudio.releaseChannel();
  channelUser_ = AudioUser::None;
}

void OutputLink::chooseOutput(const UserChoice token, const OutputKind output) {
  if (!canChoose() || output == chosen()) return;
  switch (output) {
    case OutputKind::Speaker:
      applyChoice(token, ChoiceEdit::ChooseSpeaker);
      break;
    case OutputKind::UsbDac:
      applyChoice(token, ChoiceEdit::ChooseUsbDac);
      break;
    case OutputKind::Bluetooth:
      applyChoice(token, ChoiceEdit::ChooseBluetooth);
      break;
  }
}

void OutputLink::setHeadphonesOn(const UserChoice token, const bool on) {
  if (!canSetHeadphones()) return;
  applyChoice(token, on ? ChoiceEdit::HeadphonesOn : ChoiceEdit::HeadphonesOff);
}

void OutputLink::connectNow(UserChoice) {
  if (!canConnectNow()) return;
  LOG_INF("OUT", "User: Connect now");
  const uint32_t now = millis();
  requestPolicy(AudioUser::None, RequestKind::Play, now);
  logChange(now);
}

void OutputLink::scan(UserChoice) {
  if (!canPair()) return;
  AUDIO_OWNER.pauseHolder(OutputCause::Pairing);
  const uint32_t now = millis();
  cancelFeatureRequest(now);
  if (policy_.startScan(choice(), facts(), now)) {
    pick_[0] = '\0';
    requestAt_ = now;
  } else {
    LOG_ERR("OUT", "Search not started");
  }
  logChange(now);
}

void OutputLink::pick(UserChoice, const char* address) {
  if (!canPick() || !metalio_bt::isValidAddress(address)) return;
  const uint32_t now = millis();
  snprintf(pick_, sizeof(pick_), "%s", address);
  if (policy_.startPick(choice(), facts(), now)) requestAt_ = now;
  logChange(now);
}

void OutputLink::endPairing(UserChoice) { endPairingAt(millis()); }

void OutputLink::leaveScreen(UserChoice) {
  endPairingAt(millis());
  policy_.dropTone();
}

void OutputLink::forget(const UserChoice token) {
  if (!canForget()) return;
  applyChoice(token, ChoiceEdit::Forget);
}

void OutputLink::testTone(UserChoice) {
  if (!canTestTone()) return;
  LOG_INF("OUT", "User: Test sound");
  const uint32_t now = millis();
  if (requestPolicy(AudioUser::None, RequestKind::Play, now).verdict != Verdict::Refused) policy_.wantTone();
  logChange(now);
}

bool OutputLink::canChoose() const { return !policy_.pairingBusy(); }

bool OutputLink::canConnectNow() const { return !busy() && chosen() == OutputKind::Bluetooth && haveHeadset(); }

bool OutputLink::canPair() const { return policy_.canPair(choice(), facts()); }

bool OutputLink::canPick() const { return policy_.canPick(choice(), facts()); }

bool OutputLink::canForget() const { return haveHeadset() && !policy_.pairingBusy(); }

bool OutputLink::canTestTone() const {
  if (busy()) return false;
  switch (chosen()) {
    case OutputKind::Speaker:
    case OutputKind::UsbDac:
      return true;
    case OutputKind::Bluetooth:
      return haveHeadset();
  }
  return false;
}

bool OutputLink::canSetHeadphones() const { return !policy_.pairingBusy(); }

OutputKind OutputLink::chosen() const {
  switch (SETTINGS.audio.output) {
    case AudioSettings::OUTPUT_HEADPHONES:
      return OutputKind::Bluetooth;
#if ECHOPOINT_USB_DAC
    case AudioSettings::OUTPUT_USB_DAC:
      return OutputKind::UsbDac;
#endif
    default:
      return OutputKind::Speaker;
  }
}

bool OutputLink::haveHeadset() const { return SETTINGS.audio.headsetAddress[0] != '\0'; }

bool OutputLink::headphonesOn() const { return SETTINGS.audio.btOn; }

bool OutputLink::busy() const {
  return policy_.working() || policy_.leaseHeld() || policy_.pairingBusy() || halAudio.isStreaming();
}

bool OutputLink::hasNews() const {
  return policy_.working() || policy_.pairingBusy() || (policy_.latched() && policy_.requester() == AudioUser::None);
}

LinkState OutputLink::state() const { return policy_.state(); }

PairPhase OutputLink::pairPhase() const { return policy_.pairPhase(); }

uint32_t OutputLink::revision() const { return policy_.revision() + halAudio.revision() + revision_; }

size_t OutputLink::statusText(char* out, const size_t cap) const {
  if (cap == 0) return 0;
  const LinkState state = policy_.state();
  if (state == LinkState::Restoring) return copyText(out, cap, restoringText(policy_.pairPhase(), chosen()));
  if (state == LinkState::Pairing) {
    switch (policy_.pairPhase()) {
      case PairPhase::Scanning:
        return copyText(out, cap, tr(STR_SCANNING));
      case PairPhase::Picking:
        return progressText(out, cap);
      case PairPhase::PickFailed:
        return copyText(out, cap, tr(STR_CONNECTION_FAILED));
      case PairPhase::PickSaved:
        return copyText(out, cap, tr(STR_AUDIOBOOK_CONNECTED));
      default:
        break;
    }
  }
  if (policy_.working()) return progressText(out, cap);
  if (policy_.latched() && policy_.requester() == AudioUser::None) {
    return causeText(policy_.cause(), TextForm::Short, out, cap);
  }
  char name[metalio_bt::NAME_CAPACITY];
  if (policy_.readyShown()) {
    fitName(outputName(), TextForm::Short, name, sizeof(name));
    return written(snprintf(out, cap, tr(STR_AUDIOBOOK_OUT_READY_PLAY), name), cap);
  }
  switch (chosen()) {
    case OutputKind::Speaker:
    case OutputKind::UsbDac:
      out[0] = '\0';
      return 0;
    case OutputKind::Bluetooth:
      break;
  }
  if (halAudio.headsetConnected() && linkedTo(SETTINGS.audio.headsetAddress)) {
    fitName(headsetName(), TextForm::Short, name, sizeof(name));
    return copyText(out, cap, name);
  }
  if (halAudio.link() == HalAudio::Link::Connecting) return copyText(out, cap, tr(STR_CONNECTING));
  return copyText(out, cap, haveHeadset() ? tr(STR_AUDIOBOOK_NOT_CONNECTED) : tr(STR_AUDIOBOOK_OUT_NO_HEADSET_SHORT));
}

size_t OutputLink::progressText(char* out, const size_t cap) const {
  if (cap == 0) return 0;
  out[0] = '\0';
  const uint32_t now = millis();
  const LinkState state = policy_.state();
  char name[metalio_bt::NAME_CAPACITY];
  char phase[64];
  unsigned secondsLeft = 0;
  if (state == LinkState::Pairing) {
    if (policy_.pairPhase() != PairPhase::Picking) return 0;
    secondsLeft = policy_.pickSecondsLeft(now);
    fitName(pickName(), TextForm::Short, name, sizeof(name));
    snprintf(phase, sizeof(phase), tr(STR_AUDIOBOOK_OUT_CONNECTING), name);
  } else if (!policy_.working()) {
    if (state == LinkState::Restoring) return copyText(out, cap, restoringText(policy_.pairPhase(), chosen()));
    return 0;
  } else {
    // Read at the last progress step, so the text moves every 2 s and not with each module event.
    secondsLeft = policy_.poll(policy_.requester(), policy_.progressAt()).secondsLeft;
    switch (state) {
      case LinkState::Closed:
      case LinkState::Restoring:
        copyText(phase, sizeof(phase), tr(STR_AUDIOBOOK_OUT_WAIT_MODULE));
        break;
      case LinkState::WaitGap:
      case LinkState::Switching: {
#if ECHOPOINT_USB_DAC
        if (chosen() == OutputKind::UsbDac) {
          return copyText(out, cap,
                          tr(STR_USB_DAC_STARTING));  // no countdown: the request's budget is not the USB-C wait
        }
#endif
        // A route sends SpeakerMode only from headset mode: the headphones are being let go.
        const Action last = policy_.lastAction();
        copyText(phase, sizeof(phase),
                 headsetSwitch(last, chosen()) ? tr(STR_AUDIOBOOK_OUT_HEADSET_MODE)
                 : last == Action::SpeakerMode ? tr(STR_AUDIOBOOK_OUT_DISCONNECTING)
                                               : tr(STR_AUDIOBOOK_OUT_SPEAKER_MODE));
        break;
      }
      case LinkState::Connecting:
        fitName(headsetName(), TextForm::Short, name, sizeof(name));
        snprintf(phase, sizeof(phase), tr(STR_AUDIOBOOK_OUT_CONNECTING), name);
        break;
      case LinkState::Linked:
        copyText(phase, sizeof(phase), tr(STR_AUDIOBOOK_OUT_STARTING_MUSIC));
        break;
      case LinkState::Checking:
        copyText(phase, sizeof(phase), tr(STR_AUDIOBOOK_OUT_CHECKING));
        break;
      default:
        return 0;
    }
  }
  return written(snprintf(out, cap, tr(STR_AUDIOBOOK_OUT_LEFT), phase, secondsLeft), cap);
}

size_t OutputLink::causeText(const OutputCause cause, const TextForm form, char* out, const size_t cap) const {
  if (cap == 0) return 0;
  const bool brief = form == TextForm::Short;
  const auto text = [brief](const StrId shortId, const StrId longId) { return I18N.get(brief ? shortId : longId); };
  char name[metalio_bt::NAME_CAPACITY];
  fitName(headsetName(), form, name, sizeof(name));
  switch (cause) {
    case OutputCause::None:
      break;
    case OutputCause::NoBus:
      return copyText(out, cap, tr(STR_AUDIOBOOK_START_FAILED));
    case OutputCause::UsbDacNotFound:
    case OutputCause::UsbDacUnsupported:
    case OutputCause::UsbPortPowered:
    case OutputCause::UsbDacLost:
    case OutputCause::UsbRestartNeeded:
    case OutputCause::UsbNoMemory:
#if ECHOPOINT_USB_DAC
      return copyText(out, cap, usbCauseText(cause, brief));
#else
      return copyText(out, cap, tr(STR_AUDIOBOOK_START_FAILED));
#endif
    case OutputCause::NoHeadset:
    case OutputCause::HeadphonesOff:
      if (brief) return copyText(out, cap, tr(STR_AUDIOBOOK_OUT_NO_HEADSET_SHORT));
      return written(snprintf(out, cap, tr(STR_AUDIOBOOK_OUT_NO_HEADSET), tr(STR_SETTINGS_NETWORK),
                              tr(STR_AUDIOBOOK_HEADPHONES_SETTINGS)),
                     cap);
    case OutputCause::HeadsetNotFound:
      return written(
          snprintf(out, cap, text(StrId::STR_AUDIOBOOK_OUT_NOT_FOUND_SHORT, StrId::STR_AUDIOBOOK_OUT_NOT_FOUND), name),
          cap);
    case OutputCause::NoAnswer:
      return written(
          snprintf(out, cap, text(StrId::STR_AUDIOBOOK_OUT_NO_ANSWER_SHORT, StrId::STR_AUDIOBOOK_OUT_NO_ANSWER), name),
          cap);
    case OutputCause::ModuleSilent:
      return copyText(out, cap,
                      text(StrId::STR_AUDIOBOOK_OUT_MODULE_SILENT_SHORT, StrId::STR_AUDIOBOOK_OUT_MODULE_SILENT));
    case OutputCause::NoClock:
      switch (chosen()) {
        case OutputKind::Speaker:
        case OutputKind::UsbDac:
          break;
        case OutputKind::Bluetooth:
          return copyText(out, cap, text(StrId::STR_AUDIOBOOK_OUT_NO_SOUND_SHORT, StrId::STR_AUDIOBOOK_OUT_NO_SOUND));
      }
      return copyText(out, cap, text(StrId::STR_AUDIOBOOK_OUT_NO_CLOCK_SHORT, StrId::STR_AUDIOBOOK_OUT_NO_CLOCK));
    case OutputCause::NoDmaMemory:
      if (brief) return copyText(out, cap, tr(STR_AUDIOBOOK_OUT_NO_DMA_SHORT));
      return written(snprintf(out, cap, tr(STR_AUDIOBOOK_OUT_NO_DMA), static_cast<unsigned>(dmaFree_ / 1024),
                              static_cast<unsigned>(dmaLargest_ / 1024), CHANNEL_DMA_KB),
                     cap);
    case OutputCause::AmpFailed:
      return copyText(out, cap, text(StrId::STR_AUDIOBOOK_OUT_AMP_FAILED_SHORT, StrId::STR_AUDIOBOOK_OUT_AMP_FAILED));
    case OutputCause::WriterBusy:
      return copyText(out, cap, text(StrId::STR_AUDIOBOOK_OUT_WRITER_BUSY_SHORT, StrId::STR_AUDIOBOOK_OUT_WRITER_BUSY));
    case OutputCause::ModuleBusy:
      return copyText(out, cap, text(StrId::STR_AUDIOBOOK_OUT_BUSY_SHORT, StrId::STR_AUDIOBOOK_OUT_BUSY));
    case OutputCause::HeadphonesLost:
      // Computed from the live link, so it clears when the headset drops again.
      if (chosen() == OutputKind::Bluetooth && halAudio.headsetConnected() && linkedTo(SETTINGS.audio.headsetAddress)) {
        return written(snprintf(out, cap, tr(STR_AUDIOBOOK_OUT_BACK), name), cap);
      }
      return copyText(out, cap, tr(STR_AUDIOBOOK_OUT_LOST));
    case OutputCause::OutputStalled:
#if ECHOPOINT_USB_DAC
      if (chosen() == OutputKind::UsbDac) {
        return copyText(out, cap, text(StrId::STR_USB_DAC_STALLED_SHORT, StrId::STR_USB_DAC_STALLED));
      }
#endif
      return copyText(out, cap, text(StrId::STR_AUDIOBOOK_OUT_STALLED_SHORT, StrId::STR_AUDIOBOOK_OUT_STALLED));
    case OutputCause::OutputChanged: {
      // The switch's own request tells how it went.
      const bool userRequest = policy_.hasRequest() && policy_.requester() == AudioUser::None;
      // The long form goes into a message that is not redrawn, so it never shows a countdown.
      if (userRequest && policy_.working() && brief) return progressText(out, cap);
      if (userRequest && policy_.latched() && policy_.cause() != OutputCause::OutputChanged) {
        return causeText(policy_.cause(), form, out, cap);
      }
      fitName(outputName(), form, name, sizeof(name));
      return written(
          snprintf(out, cap, policy_.readyShown() ? tr(STR_AUDIOBOOK_OUT_READY_PLAY) : tr(STR_AUDIOBOOK_OUT_CHANGED),
                   name),
          cap);
    }
    case OutputCause::SpeakerReset:
      return copyText(out, cap, tr(STR_AUDIOBOOK_OUT_SPEAKER_RESET));
    case OutputCause::Pairing: {
      const LinkState state = policy_.state();
      const bool pairing = state == LinkState::Pairing || state == LinkState::Restoring;
      return copyText(out, cap, pairing ? tr(STR_AUDIOBOOK_OUT_PAIRING) : tr(STR_AUDIOBOOK_OUT_PAIRING_PLAY));
    }
  }
  out[0] = '\0';
  return 0;
}

const char* OutputLink::outputName() const {
  switch (chosen()) {
    case OutputKind::Speaker:
      return tr(STR_AUDIOBOOK_SPEAKER);
    case OutputKind::UsbDac:
#if ECHOPOINT_USB_DAC
      if (halAudio.usbStage() == HalAudio::UsbStage::Streaming && halAudio.usbDeviceName()[0] != '\0') {
        return halAudio.usbDeviceName();
      }
      return tr(STR_USB_DAC_NAME);
#else
      return tr(STR_AUDIOBOOK_SPEAKER);
#endif
    case OutputKind::Bluetooth:
      return headsetName();
  }
  return tr(STR_AUDIOBOOK_SPEAKER);
}

size_t OutputLink::outputShortName(char* out, const size_t cap) const {
  if (cap == 0) return 0;
  fitName(outputName(), TextForm::Short, out, cap);
  return strlen(out);
}

audiocore::OutputBadge OutputLink::badge() const {
  const bool userRequest = policy_.hasRequest() && policy_.requester() == AudioUser::None;
  const bool working = audiocore::badgeWorking(policy_.state(), policy_.working(), userRequest, policy_.pairingBusy());
  const bool linked = halAudio.output() == HalAudio::Output::Headphones && halAudio.headsetConnected() &&
                      linkedTo(SETTINGS.audio.headsetAddress);
  return audiocore::outputBadge(chosen(), working, linked);
}

size_t OutputLink::usbRowText(char* out, const size_t cap) const {
  if (cap == 0) return 0;
  out[0] = '\0';
#if ECHOPOINT_USB_DAC
  const char* device = halAudio.usbDeviceName();
  if (halAudio.usbStage() == HalAudio::UsbStage::Streaming && device[0] != '\0') return copyText(out, cap, device);
  if (lastUsbCause_ != OutputCause::None) return causeText(lastUsbCause_, TextForm::Short, out, cap);
#endif
  return 0;
}

audiocore::MemoryReserve OutputLink::readAloudReserve() const {
#if ECHOPOINT_USB_DAC
  return audiocore::usbSessionReserve(chosen(), halAudio.usbStage() == HalAudio::UsbStage::Streaming,
                                      {UsbDacHost::SESSION_INTERNAL_BYTES, UsbDacHost::SESSION_DMA_BYTES},
                                      halAudio.channelUp(), CHANNEL_DMA_BYTES);
#else
  return {};
#endif
}

#if ECHOPOINT_USB_DAC
bool OutputLink::closeUsb() {
  if (!halAudio.stopUsbNow()) LOG_ERR("OUT", "The USB-C session did not stop in time");
  return halAudio.usbReleased();
}

// A session ends when nothing uses it (usbIdleStep): another output is chosen, no request waits for a device,
// or no stream ran for USB_IDLE_MS. An idle stop is no detach: the policy does not latch it.
void OutputLink::tickUsbIdle(const uint32_t now) {
  const LinkState state = policy_.state();
  const bool becameReady = state == LinkState::Ready && usbLastState_ != LinkState::Ready;
  usbLastState_ = state;
  const HalAudio::UsbStage stage = halAudio.usbStage();
  const bool named = halAudio.usbDeviceName()[0] != '\0';
  if (stage != usbShownStage_ || named != usbShownNamed_) {
    usbShownStage_ = stage;
    usbShownNamed_ = named;
    revision_++;  // the Audio Output row shows the stage and the device name
  }
  if (stage == HalAudio::UsbStage::Off || stage == HalAudio::UsbStage::Failed) usbStopSent_ = false;
  if (stage == HalAudio::UsbStage::Streaming) lastUsbCause_ = OutputCause::None;  // the last session worked
  const audiocore::UsbIdleResult idle =
      audiocore::usbIdleStep(static_cast<audiocore::UsbStage>(stage), chosen(), halAudio.isStreaming(),
                             policy_.working(), becameReady, usbActiveAt_, now);
  usbActiveAt_ = idle.activeMs;
  if (idle.step == audiocore::UsbIdleStep::None || usbStopSent_) return;
  switch (idle.step) {
    case audiocore::UsbIdleStep::StopNotChosen:
      LOG_INF("OUT", "USB-C not chosen: session off");
      break;
    case audiocore::UsbIdleStep::StopUnused:
      LOG_INF("OUT", "USB-C session unused: off");
      break;
    case audiocore::UsbIdleStep::StopIdle:
      LOG_INF("OUT", "USB-C idle for %u s: session off", static_cast<unsigned>(audiocore::USB_IDLE_MS / 1000));
      break;
    case audiocore::UsbIdleStep::None:
      break;
  }
  usbStopSent_ = true;
  halAudio.stopUsbAsync();
}
#endif

bool OutputLink::restoreChosen() {
  if (!audiocore::restoreAtBoot(chosen(), policy_.state(), headphonesOn(), haveHeadset())) return false;
  [[maybe_unused]] const auto freeBefore = static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  [[maybe_unused]] const auto largestBefore =
      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  [[maybe_unused]] const uint32_t start = millis();
  if (!open()) {
    LOG_ERR("OUT", "Boot: the audio bus did not open");
    return false;
  }
  const uint32_t now = millis();
  policy_.beginRestore(now);
  requestAt_ = now;
  LOG_INF("OUT", "Boot: speaker mode once; open %u ms, internal free %u -> %u B, largest %u -> %u B",
          static_cast<unsigned>(now - start), freeBefore,
          static_cast<unsigned>(heap_caps_get_free_size(MALLOC_CAP_INTERNAL)), largestBefore,
          static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL)));
  logChange(now);
  return true;
}

bool OutputLink::parkForSleep(const uint32_t budgetMs) {
#if ECHOPOINT_USB_DAC
  closeUsb();  // the boost and the port go back before sleep
#endif
  // No I2C on the way into sleep: opening the bus or a stream switches the amplifier.
  if (!halAudio.isOpen()) return true;
  if (halAudio.isStreaming()) {
    LOG_ERR("OUT", "Sleep park skipped: a stream still runs");
    return false;
  }
  const OutputKind driver = toKind(halAudio.output());
  const bool connecting = halAudio.link() == HalAudio::Link::Connecting || halAudio.awaitsLateConnect();
  if (!audiocore::parkBeforeSleep(driver, halAudio.modeKnown(), halAudio.headsetConnected(), connecting)) {
    return true;
  }
  const uint32_t start = millis();
  const HalAudio::Cmd cmd = audiocore::parkStep(driver) == audiocore::ParkStep::SelectSpeaker
                                ? halAudio.selectOutput(HalAudio::Output::Speaker)
                                : halAudio.renewSpeakerMode();
  if (cmd == HalAudio::Cmd::Refused) {
    LOG_ERR("OUT", "Sleep park: speaker mode refused");
    return false;
  }
  // The switch above arms HalAudio's watch for a connect that had gone out. While it holds, a late answer can
  // still come; poll() then queues the speaker pair once more.
  const bool answerAwaited = halAudio.awaitsLateConnect();
  const uint32_t budget = answerAwaited ? SLEEP_PARK_CONNECT_MS : budgetMs;
  // poll() sends the queued steps; the last one, AT+MODE=1, has left the UART when the queue is empty.
  while ((halAudio.commandsQueued() || halAudio.awaitsLateConnect()) &&
         static_cast<int32_t>(millis() - start) < static_cast<int32_t>(budget)) {
    halAudio.poll();
    delay(10);
  }
  const bool sent = !halAudio.commandsQueued();
  LOG_INF("OUT", "Sleep park: speaker mode %s after %u ms", sent ? "sent" : "not sent",
          static_cast<unsigned>(millis() - start));
  if (answerAwaited) {
    LOG_INF("OUT", "Sleep park: a connect was running; %s",
            halAudio.awaitsLateConnect() ? "no answer before the budget ended" : "its answer was handled or ended");
  }
  return sent;
}

audiocore::Choice OutputLink::choice() const {
  return audiocore::Choice{.output = chosen(), .haveHeadset = haveHeadset(), .headphonesOn = headphonesOn()};
}

ModuleFacts OutputLink::facts() const {
  ModuleFacts f;
  f.open = halAudio.isOpen();
  f.halOutput = toKind(halAudio.output());
  f.modeKnown = halAudio.modeKnown();
  f.modeSettled = halAudio.modeSettled();
  f.commandsQueued = halAudio.commandsQueued();
  f.commandsSent = halAudio.commandsSent();
  f.link = toModuleLink(halAudio.link());
  f.linkEnd = toLinkEnd(halAudio.linkEnd());
  f.headsetConnected = halAudio.headsetConnected();
  f.headsetReady = halAudio.headsetReady();
  f.linkDrops = halAudio.linkDrops();
  f.linkedToSaved = f.headsetConnected && linkedTo(SETTINGS.audio.headsetAddress);
  f.linkedToPick = f.headsetConnected && linkedTo(pick_);
  f.busy = halAudio.isBusy();
  f.clockConfirmed = halAudio.clockConfirmed();
  f.rxBytes = halAudio.rxBytes();
  f.streaming = halAudio.isStreaming();
  f.stallMs = halAudio.stallMs();
#if ECHOPOINT_USB_DAC
  static_assert(
      static_cast<int>(HalAudio::UsbStage::Off) == static_cast<int>(audiocore::UsbStage::Off) &&
          static_cast<int>(HalAudio::UsbStage::Starting) == static_cast<int>(audiocore::UsbStage::Starting) &&
          static_cast<int>(HalAudio::UsbStage::Waiting) == static_cast<int>(audiocore::UsbStage::Waiting) &&
          static_cast<int>(HalAudio::UsbStage::Streaming) == static_cast<int>(audiocore::UsbStage::Streaming) &&
          static_cast<int>(HalAudio::UsbStage::Failed) == static_cast<int>(audiocore::UsbStage::Failed),
      "the USB stage enums line up");
  // Detaches first: a power-watch trip between the reads then shows as Failed with its cause, not as Lost.
  f.usbDetaches = halAudio.usbDetaches();
  f.usbStage = static_cast<audiocore::UsbStage>(halAudio.usbStage());
  if (f.usbStage == audiocore::UsbStage::Failed) f.usbCause = usbFailCause(halAudio.usbFail());
#endif
  return f;
}

// Module events carry no address: a link the module re-makes by itself counts as the address last asked for.
bool OutputLink::linkedTo(const char* address) const {
  return address[0] != '\0' && strcmp(halAudio.connectedAddress(), address) == 0;
}

const char* OutputLink::pickName() const {
  for (size_t i = 0; i < halAudio.deviceCount(); i++) {
    const HalAudio::Device& device = halAudio.device(i);
    if (strcmp(device.address, pick_) == 0 && device.name[0] != '\0') return device.name;
  }
  return pick_;
}

void OutputLink::perform(const Action action, const uint32_t now, const bool storageFree) {
  CmdResult result = CmdResult::Queued;
  switch (action) {
    case Action::None:
      return;
    case Action::Open:
      result = halAudio.begin() ? CmdResult::Queued : CmdResult::Refused;
      break;
    case Action::SpeakerMode:
      if (policy_.state() == LinkState::Restoring && halAudio.isBusy()) halAudio.note(RESTORE_BUSY);
      result = toResult(halAudio.selectOutput(HalAudio::Output::Speaker));
      break;
    case Action::RenewSpeaker:
      result = toResult(halAudio.renewSpeakerMode());
      break;
    case Action::Relink:
      result = toResult(halAudio.relink(SETTINGS.audio.headsetAddress));
      break;
    case Action::ConnectSaved:
    case Action::Scan:
    case Action::ConnectPick: {
      // Headset mode first; nothing more is sent when that was refused.
      const HalAudio::Cmd mode = halAudio.selectOutput(HalAudio::Output::Headphones);
      HalAudio::Cmd second = HalAudio::Cmd::Refused;
      if (mode != HalAudio::Cmd::Refused) {
        if (action == Action::Scan) {
          second = halAudio.startScan();
        } else {
          second = halAudio.connect(action == Action::ConnectPick ? pick_ : SETTINGS.audio.headsetAddress);
        }
      }
      result = combine(mode, second);
      break;
    }
    case Action::Probe: {
      const uint8_t step = policy_.checkStep();
      [[maybe_unused]] const unsigned long probeStartMs = millis();
      const ProbeResult probe = toProbe(halAudio.probeClock());
      LOG_DBG("OUT", "Clock check step %u: %s, %lu ms", static_cast<unsigned>(step),
              PROBE_NAMES[static_cast<size_t>(probe)], millis() - probeStartMs);
      if (probe == ProbeResult::NoChannel) noteDma();
      policy_.onProbe(probe, now);
      noteProbe(probe, step);
      return;
    }
    case Action::PlayTone: {
      // Blocks the main loop for about a second; HalAudio logs whether the tone played.
      const OutputCause cause = toneCause(halAudio.playTestTone(TEST_TONE_MS, SETTINGS.audio.volume));
      if (cause == OutputCause::NoDmaMemory) noteDma();
#if ECHOPOINT_USB_DAC
      usbActiveAt_ = millis();  // the tone blocked for about a second
#endif
      policy_.onTone(cause, now);
      return;
    }
    case Action::UsbMode:
#if ECHOPOINT_USB_DAC
      usbStopSent_ = false;  // a restart in the tick the old session ended is never seen Off by tickUsbIdle
#endif
      result = toResult(halAudio.selectOutput(HalAudio::Output::UsbDac));
      break;
    case Action::SavePick:
      // USB Drive owns the card meanwhile; the policy asks again on the next tick.
      if (!storageFree) return;
      savePick();
      policy_.onPickSaved(now);
      return;
  }
  policy_.onCommand(action, result, now);
  // Only the third NotNeeded in a row ends a request this way.
  if (result == CmdResult::NotNeeded && policy_.state() == LinkState::Failed &&
      policy_.cause() == OutputCause::ModuleBusy) {
    halAudio.note("route loop");
  }
}

void OutputLink::logChange(const uint32_t now) {
  const LinkState state = policy_.state();
  const OutputCause cause = policy_.cause();
  const uint8_t step = policy_.checkStep();
  if (state == loggedState_ && cause == loggedCause_ && step == loggedCheckStep_) return;
  [[maybe_unused]] const uint32_t ms = now - requestAt_;
  LOG_INF("OUT", "%s -> %s cause %s %u.%u s rx %u B %u lines", STATE_NAMES[static_cast<size_t>(loggedState_)],
          STATE_NAMES[static_cast<size_t>(state)],
          static_cast<size_t>(cause) < CAUSE_COUNT ? CAUSE_NAMES[static_cast<size_t>(cause)] : "?",
          static_cast<unsigned>(ms / 1000), static_cast<unsigned>(ms % 1000 / 100),
          static_cast<unsigned>(halAudio.rxBytes()), static_cast<unsigned>(halAudio.rxLines()));
#if ECHOPOINT_USB_DAC
  if (isUsbCause(cause)) lastUsbCause_ = cause;
#endif
  loggedState_ = state;
  loggedCause_ = cause;
  loggedCheckStep_ = step;
}

void OutputLink::noteDma() {
  dmaFree_ = static_cast<uint32_t>(heap_caps_get_free_size(MALLOC_CAP_DMA));
  dmaLargest_ = static_cast<uint32_t>(heap_caps_get_largest_free_block(MALLOC_CAP_DMA));
  revision_++;
  LOG_ERR("OUT", "No DMA memory for the audio channel: %u B free, largest block %u B", static_cast<unsigned>(dmaFree_),
          static_cast<unsigned>(dmaLargest_));
}

OutputPoll OutputLink::requestPolicy(const AudioUser user, const RequestKind kind, const uint32_t now) {
  const bool wasActive = policy_.working() || policy_.leaseHeld();
  const OutputPoll poll = policy_.request(user, kind, choice(), facts(), now);
  // A feature's repeated request or its join keeps the running request's start.
  if (poll.verdict == Verdict::Working && (!wasActive || user == AudioUser::None)) requestAt_ = now;
  return poll;
}

// After pauseHolder(): the holder's pause cancels its own request, so one still active is a fault.
void OutputLink::cancelFeatureRequest(const uint32_t now) {
  const AudioUser user = policy_.requester();
  if (!policy_.hasRequest() || user == AudioUser::None || !(policy_.working() || policy_.leaseHeld())) return;
  LOG_ERR("OUT", "Feature %u kept its output request after a pause; cancelled", static_cast<unsigned>(user));
  policy_.cancel(user, now);
}

void OutputLink::endPairingAt(const uint32_t now) {
  if (policy_.state() != LinkState::Pairing) return;
  policy_.endPairing(now);
  requestAt_ = now;
  logChange(now);
}

// The Module Log keeps one line per clock check.
void OutputLink::noteProbe(const ProbeResult result, const uint8_t stepBefore) {
  if (result == ProbeResult::Ok) {
    char text[24];
    snprintf(text, sizeof(text), "check ok (step %u)", static_cast<unsigned>(stepBefore));
    halAudio.note(text);
    return;
  }
  if (result != ProbeResult::NoClock) return;
  const char* text = "no clock after all steps";
  if (!policy_.latched()) {
    const bool later = policy_.checkStep() >= 2;
    switch (chosen()) {
      case OutputKind::Speaker:
      case OutputKind::UsbDac:
        text = later ? "no clock: waiting" : "no clock: speaker mode again";
        break;
      case OutputKind::Bluetooth:
        text = later ? "no clock: reconnect" : "no clock: waiting";
        break;
    }
  }
  halAudio.note(text);
}

void OutputLink::applyChoice(UserChoice, const ChoiceEdit edit) {
  const ChoiceChange change = applyChoiceEdit(SETTINGS.audio, edit);
  if (!change.saved) return;  // refused: Bluetooth while Off or with none saved
  SETTINGS.saveToFile();
  revision_++;
  LOG_INF("OUT", "Choice: output %s, headphones %s, headset %s", outputName(), headphonesOn() ? "on" : "off",
          haveHeadset() ? "saved" : "none");
  if (change.outputChanged) {
    // The holder's pause cancels its request and stops its stream before the switch starts.
    AUDIO_OWNER.pauseHolder(OutputCause::OutputChanged);
    const uint32_t now = millis();
    cancelFeatureRequest(now);
    requestPolicy(AudioUser::None, RequestKind::Play, now);
    logChange(now);
  } else if (edit == ChoiceEdit::Forget) {
    endPairingAt(millis());  // a pick's link goes with the forgotten headphones
  }
}

// The pick becomes the saved headset; the output choice is left as it is.
void OutputLink::savePick() {
  auto& audio = SETTINGS.audio;
  static_assert(sizeof(audio.headsetAddress) == sizeof(pick_), "a pick holds one headset address");
  memcpy(audio.headsetAddress, pick_, sizeof(audio.headsetAddress));
  snprintf(audio.headsetName, sizeof(audio.headsetName), "%s", halAudio.connectedName());
  SETTINGS.saveToFile();
  revision_++;
  LOG_INF("OUT", "Headphones saved: %s", audio.headsetName);
}

void tickOutput(const bool storageFree) { OUTPUT_LINK.tick(storageFree); }

size_t outputStatus(char* out, const size_t cap) { return OUTPUT_LINK.statusText(out, cap); }

size_t playbackStateText(const PlayerSnapshot& snapshot, char* out, const size_t cap) {
  if (cap == 0) return 0;
  if (snapshot.problem == PlaybackProblem::Track) return copyText(out, cap, tr(STR_AUDIOBOOK_TRACK_FAILED));
  if (snapshot.problem == PlaybackProblem::PlaceUnreachable) {
    char clock[16];
    formatClock(clock, sizeof(clock), snapshot.chapterElapsedMs);
    return written(snprintf(out, cap, tr(STR_AUDIOBOOK_PLACE_UNREACHABLE), clock), cap);
  }
  if (snapshot.outputCause != OutputCause::None) {
    return OUTPUT_LINK.causeText(snapshot.outputCause, TextForm::Short, out, cap);
  }
  if (snapshot.problem == PlaybackProblem::Output) return copyText(out, cap, tr(STR_AUDIOBOOK_START_FAILED));
  if (snapshot.waitingForOutput) return OUTPUT_LINK.progressText(out, cap);
  if (snapshot.finished) return copyText(out, cap, tr(STR_AUDIOBOOK_FINISHED));
  return copyText(out, cap, snapshot.playing ? tr(STR_AUDIOBOOK_PLAYING) : tr(STR_AUDIOBOOK_PAUSED));
}

}  // namespace audiobook

#endif
