#pragma once
// Domain facts about the Opal C1. Pure: standard library only.
//
// Everything here is a measured fact from docs/knowledge-base; nothing in
// core/ may include a hardware or OS header (tests/check_architecture.sh).

#include <map>
#include <string>

namespace opalctl::core {

// The faces the camera shows on the USB bus (knowledge base 03).
enum class Personality {
    Absent,      // not on the bus
    Rom,         // 03e7:2485, momentary
    Bootloader,  // 03e7:f63c
    Flash,       // 03e7:f63d, the shipped autonomous camera
    RamStock,    // 03e7:f63b, bcdDevice != 4.10: stock firmware in RAM
    RamOpal,     // 03e7:f63b, bcdDevice 4.10: the camera's own firmware in RAM
};

Personality classify(unsigned productId, unsigned bcdDevice);
const char* name(Personality p);

struct BusState {
    Personality personality = Personality::Absent;
    int speedMbps = 0;  // 5000 = SuperSpeed; 480 on a degraded link (KB 08.7)
    std::string port;   // bus-port path, e.g. "4-1"
    // How long the device has been on the bus in this personality, or -1
    // when the system does not say.
    double connectedSeconds = -1;
};

// The firmware must not be asked to stream while it is still bringing its
// graph up: it drops off the bus one to two seconds after stream-on, with
// nothing on its console. Measured 2026-11-18, on both personalities:
//   flash firmware  stream opened 3 or 5 s after enumeration: died 6 of 6;
//                   opened at 6 s or later: survived 10 of 10.
//   RAM-booted      with the detection network in the graph, stream opened
//                   at boot completion: died 8 of 10; opened 6 s after boot:
//                   survived 6 of 6. Without the network, opening at once
//                   never failed (30+ sessions), but the wait costs little.
constexpr double kStreamOnSettleSeconds = 6.0;

// How long the camera must have been on its own firmware before it may be
// booted into RAM. Firmware booted sooner dies about three seconds after the
// boot: every session started within about 8 s of the flash firmware
// appearing was lost (9 of 9 on 2026-11-18), none started on a camera that
// had rested. 12 s is that figure with a margin; the edge was not measured.
constexpr double kFlashRestSeconds = 12.0;

// Seconds still to wait before a boot, given how long the system says the
// camera has been connected (-1: it does not say, so nothing can be waited
// for here and the caller must use its own clock).
inline double restRemaining(double connectedSeconds, double rest = kFlashRestSeconds) {
    if(connectedSeconds < 0 || connectedSeconds >= rest) return 0;
    return rest - connectedSeconds;
}

// The graph the host asks the firmware to build. It is the shipped graph,
// node for node and byte for byte (the pipeline stored in the firmware image
// was decoded and compared), plus two additions: a control input and a
// preview output for the host. Each field is one way to depart from that.
enum class Autofocus { Host, Builtin, Pdaf, Off };
const char* name(Autofocus a);

// The sensor area the 16:9 picture is scaled from; regions are given in it.
constexpr int kSensorWidth = 3840;
constexpr int kSensorHeight = 2160;

// The picture sizes the video interface offers on USB 3.
inline bool isVideoSize(int w, int h) {
    return (w == 3840 && h == 2160) || (w == 2560 && h == 1440) || (w == 1920 && h == 1080) || (w == 1280 && h == 720);
}
// A size no video mode uses. The firmware's video sender transmits only
// frames of the selected mode's size, so a scaler set to this one lets the
// sender run dry while the host still reads: nothing is left in it when the
// stream is then closed. What a 4K stream leaves behind otherwise hangs the
// next stream start (knowledge base 11, item 16).
constexpr int kDrainWidth = 640;
constexpr int kDrainHeight = 360;
// How long a client that announced a close is believed without hearing
// that the video is open again.
constexpr double kDrainHoldSeconds = 20.0;

struct GraphSpec {
    std::string firmwarePath;
    std::string tuningPath;
    bool usb2 = false;
    bool control = true;              // XLinkIn -> ColorCamera.inputControl
    // Who focuses. Host is the default: see core/focus.hpp for why neither
    // of the firmware's own loops is used. Builtin is the firmware's
    // continuous autofocus, Pdaf is Opal's node from the shipped graph (the
    // detection network can feed it), Off leaves the lens where it is.
    Autofocus autofocus = Autofocus::Host;
    // The preview stream carries no pixels - except under host autofocus,
    // which measures sharpness on them and always gets them.
    bool previewMetadataOnly = true;
    bool microphoneNodes = false;     // AudioMic -> UAC in the host graph
    // Diagnostic only, with microphoneNodes: 0 = both nodes linked (shipped
    // topology), 1 = AudioMic alone, 2 = UAC alone, 3 = both, not linked.
    int microphoneVariant = 0;
    bool holdSensorPower = false;     // keep the supply GPIOs up on stream-off
    // The shipped graph's neural network (preview -> DetectionNetwork, and
    // on to the PDAF node when that is used). Leave it out only to
    // experiment: without it a stream that was stopped does not reliably
    // start again.
    std::string detectionBlobPath;
    // How much of its console the firmware sends to the host: "debug",
    // "warn" or "off".
    std::string firmwareLog = "debug";
    // How long the firmware waits for the host's keepalive before it resets
    // itself; 0 switches that watchdog off. The camera booting on its own
    // has no such watchdog, and with it the firmware reset on stream
    // restarts: 8 of 126 at the host library's 1.5 s, 5 of 353 at 10 s,
    // 0 of 300 with it off (stored firmware: 0 of 180). Off means firmware
    // whose host died stays up until it is reset; `serve --reclaim` does
    // that.
    int watchdogMs = 0;
    // Leave out the preview output to the host: with --no-control this is
    // the shipped graph and nothing else. No telemetry, no host autofocus.
    bool preview = true;
};

std::map<std::string, std::string> describe(const GraphSpec& g);

}  // namespace opalctl::core
