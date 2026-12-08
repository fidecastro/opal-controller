#pragma once
// Session supervision as pure decisions over facts. The application layer
// gathers samples (bus state, link state, frame counters, device log lines)
// and this module says what they mean. No IO, no clock: time arrives as an
// argument, so every failure the camera has shown can be replayed in a test.

#include <optional>
#include <string>

#include "opalctl/core/model.hpp"

namespace opalctl::core {

enum class Outcome {
    Clean,         // ran for the requested time
    Interrupted,   // stopped by the operator
    Refused,       // camera was not in a state we may boot from
    BootFailed,    // the RAM boot or graph build threw
    NoVideoNode,   // booted, but the UVC interface never appeared
    NoFrames,      // video opened, but the sensor never produced
    Stalled,       // frames flowed, then stopped, device still present
    DeviceLost,    // the camera left the RAM personality mid-session
    HostLinkLost,  // the control link died; the device may still stream
    SensorLinkLost,  // the firmware keeps reporting a dead sensor link while no frames flow
};
const char* name(Outcome o);

// Things worth counting in the firmware's console log.
enum class LogMark { None, MipiStart, MipiTimeout, MipiError, Fatal, Watchdog };
LogMark classifyLog(const std::string& line);
const char* name(LogMark m);

struct MonitorConfig {
    double firstFrameDeadline = 20.0;  // seconds from video open to a frame
    double stallSeconds = 5.0;         // no new frame for this long = stall
    // The personality the camera must keep for the session to be alive.
    Personality expected = Personality::RamOpal;
};

struct Sample {
    double t = 0;  // seconds, any monotonic origin
    Personality personality = Personality::Absent;
    bool linkAlive = false;
    long videoFrames = 0;
};

// Image measurements taken from the video the camera delivers. Sharpness is
// a relative figure (mean absolute Laplacian of the central luma): it means
// nothing alone, but its movement over time shows the lens hunting.
struct ImageStats {
    double meanLuma = -1;   // 0..255, -1 before the first measurement
    double sharpness = -1;
};

// Spread of a series as a fraction of its mean: 0 for a steady image.
double relativeSpread(const double* values, int count);

// Watches one streaming session, from the moment the video device is opened.
class SessionMonitor {
   public:
    explicit SessionMonitor(MonitorConfig cfg, double startTime);

    // Returns an outcome when the session is over, nothing while it is healthy.
    std::optional<Outcome> feed(const Sample& s);

    bool streaming() const { return firstFrameAt_ >= 0; }
    // Seconds from video open to the first frame, or -1 if none arrived.
    double timeToFirstFrame() const { return firstFrameAt_ < 0 ? -1 : firstFrameAt_ - start_; }

   private:
    MonitorConfig cfg_;
    double start_;
    double firstFrameAt_ = -1;
    long lastFrames_ = 0;
    double lastProgress_ = 0;
};

// How many sensor-link errors one chunk of firmware console text holds.
int countSensorLinkErrors(const std::string& text);

// Watches for a sensor link the firmware cannot bring back.
//
// Measured 2026-11-18: after one stream stop the firmware went on logging
// "MIPI timeout" about 15 times a second with nothing streaming. The next
// stream start then stalled within a second and the camera left the bus.
// A healthy stop logs the line a handful of times and falls silent. Seen
// while idle, the broken state can be cleared (by ending the session) before
// anyone asks for a picture.
class SensorLinkWatch {
   public:
    // errors: running total from countSensorLinkErrors; streaming: frames
    // are arriving. True once the link is judged broken.
    bool feed(double t, long errors, bool streaming);

    static constexpr double kGraceSeconds = 2.0;   // a stop's own burst of errors
    static constexpr double kWindowSeconds = 2.0;
    static constexpr long kErrorsPerWindow = 20;   // the flood is ~30 per window

   private:
    double idleSince_ = -1, windowAt_ = -1;
    long windowCount_ = 0;
};

}  // namespace opalctl::core
