#pragma once
// Application layer: the long-running service. It owns the camera for as
// long as it runs: boots the firmware, waits out the settle time, reports
// ready, relays commands, and ends when the camera or the link is lost.
// It never opens the video device: in service mode that is the client's.

#include <atomic>
#include <map>
#include <string>

#include "opalctl/app/autofocus.hpp"
#include "opalctl/core/model.hpp"
#include "opalctl/core/session.hpp"
#include "opalctl/ports/ports.hpp"

namespace opalctl::app {

struct ServiceConfig {
    core::GraphSpec graph;
    double flashDeadline = 90;    // wait this long for a bootable camera
    // ...and for it to have been there this long. Firmware booted into RAM
    // sooner after the camera's own boot dies about three seconds later:
    // every session started within about 8 s of the flash firmware
    // appearing was lost (9 of 9 on 2026-11-18), none started later.
    double flashDwell = core::kFlashRestSeconds;
    double settleSeconds = core::kStreamOnSettleSeconds;
    int bootAttempts = 3;
    // A camera found running Opal's firmware from RAM has a host session
    // already. If that host died (it was killed, or it crashed) while
    // nothing was streaming, the firmware carries on without it and never
    // returns to flash by itself (measured: still there after 90 s). With
    // reclaim, the service resets such a camera to its bootloader once it
    // has seen it stay that way for reclaimAfter seconds. Only for a caller
    // that knows no other controller owns the camera.
    bool reclaim = false;
    double reclaimAfter = 4;
    double pollInterval = 0.2;
};

class Service {
   public:
    Service(ports::CameraPort& camera, ports::BusPort& bus, ports::CommandPort& commands, ports::RecorderPort& recorder, ports::ClockPort& clock)
        : camera_(camera),
          bus_(bus),
          commands_(commands),
          recorder_(recorder),
          clock_(clock),
          autofocus_(camera, [this](const std::string& kind, std::map<std::string, std::string> fields) { emit(kind, std::move(fields)); }) {}

    // Runs until stopped, or until the session ends by itself. Returns how
    // it ended: Interrupted (asked to stop), Refused, BootFailed, DeviceLost
    // or HostLinkLost.
    core::Outcome run(const ServiceConfig& cfg);

   private:
    enum class State { Waiting, Booting, Settling, Ready, Ended };
    std::string handle(const std::string& line);
    bool awaitBootable(const ServiceConfig& cfg);
    void emit(const std::string& kind, std::map<std::string, std::string> fields = {});
    void serve();
    void trackStream();
    void applySettings();
    bool focusByHost(const core::ControlRequest& r);
    std::string focusState() const;

    ports::CameraPort& camera_;
    ports::BusPort& bus_;
    ports::CommandPort& commands_;
    ports::RecorderPort& recorder_;
    ports::ClockPort& clock_;
    State state_ = State::Waiting;
    // The firmware silently drops controls that arrive while the sensor is
    // not streaming (measured: a focus position sent before stream-on never
    // reached the lens). So the service keeps the latest request per setting
    // and sends them all each time the stream starts.
    std::map<std::string, core::ControlRequest> settings_;
    bool streaming_ = false;
    long lastFrames_ = 0;
    double lastFrameAt_ = -1;
    double streamSince_ = -1;
    bool settingsSent_ = false;
    // A client has said it is about to close the video ("drain") and has
    // not yet said it is open again ("resume").
    bool drained_ = false;
    double drainedAt_ = -1;
    Autofocus autofocus_;
    std::atomic<long> sensorLinkErrors_{0};  // counted on the console thread
    core::SensorLinkWatch sensorLink_;
    bool hostFocus_ = false;
    bool quit_ = false;
    std::string detail_;
};

}  // namespace opalctl::app
