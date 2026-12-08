#pragma once
// Application layer: one supervised session, and the soak that repeats it.
// Depends on core/ and ports/ only.

#include <map>
#include <string>

#include "opalctl/core/model.hpp"
#include "opalctl/core/session.hpp"
#include "opalctl/ports/ports.hpp"

namespace opalctl::app {

struct SessionConfig {
    core::GraphSpec graph;
    double seconds = 60;             // how long a healthy session runs
    double videoNodeDeadline = 15;   // boot to UVC node
    // Hybrid only: wait after boot before stream-on (see the constant).
    double videoOpenDelay = core::kStreamOnSettleSeconds;
    // A camera on its own firmware is given this long there before a boot.
    double flashRest = core::kFlashRestSeconds;
    double returnToFlashDeadline = 90;
    double pollInterval = 0.25;
    core::MonitorConfig monitor;
};

struct SessionReport {
    core::Outcome outcome = core::Outcome::Refused;
    std::string detail;
    double bootSeconds = -1;
    double timeToFirstFrame = -1;
    double streamedSeconds = 0;
    long videoFrames = 0;
    long previewFrames = 0;
    std::map<std::string, int> logMarks;
    // Image measurements over the streamed part of the session.
    double meanLuma = -1;
    double meanSharpness = -1;
    double sharpnessSpread = -1;  // relative; high means the lens kept moving
};

class SessionRunner {
   public:
    SessionRunner(ports::CameraPort& camera, ports::BusPort& bus, ports::VideoPort& video, ports::RecorderPort& recorder, ports::ClockPort& clock)
        : camera_(camera), bus_(bus), video_(video), recorder_(recorder), clock_(clock) {}

    SessionReport run(const SessionConfig& cfg);

    // Watches the camera on its own flash firmware, without booting anything:
    // the same measurements as run(), for comparing shipped behaviour to ours.
    SessionReport observe(const SessionConfig& cfg);

    // Waits for the camera to be back on its flash firmware after a session.
    // False means it did not return (bootloader loop: needs a power decay).
    bool awaitFlash(double deadlineSeconds);

   private:
    SessionReport stream(const SessionConfig& cfg, SessionReport r, core::Personality expected, bool cameraOpen);
    SessionReport finish(SessionReport r);  // records the outcome event
    void emit(const std::string& kind, std::map<std::string, std::string> fields = {});

    ports::CameraPort& camera_;
    ports::BusPort& bus_;
    ports::VideoPort& video_;
    ports::RecorderPort& recorder_;
    ports::ClockPort& clock_;
};

}  // namespace opalctl::app
