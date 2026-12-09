#include "opalctl/app/service.hpp"

#include <cstdio>
#include <stdexcept>

namespace opalctl::app {

using core::Outcome;
using core::Personality;

void Service::emit(const std::string& kind, std::map<std::string, std::string> fields) {
    recorder_.record(core::Event{clock_.wall(), kind, std::move(fields)});
}

void Service::serve() {
    commands_.poll([this](const std::string& line) { return handle(line); });
}

// Protocol: "status" | "quit" | a control line (core/control.hpp). Replies
// start with "ok" or "error"; status replies "ok <state> [detail]".
std::string Service::handle(const std::string& line) {
    const std::string verb = line.substr(0, line.find(' '));

    if(verb == "status") {
        const char* names[] = {"waiting", "booting", "settling", "ready", "ended"};
        std::string reply = std::string("ok ") + names[static_cast<int>(state_)];
        if(state_ == State::Ready) {
            const auto t = camera_.telemetry();
            reply += std::string(" streaming=") + (streaming_ ? "1" : "0") + " frames=" + std::to_string(t.frames) + " lens=" + std::to_string(t.lensPosition) + " exposure_us=" + std::to_string(t.exposureUs)
                     + " iso=" + std::to_string(t.iso) + " focus=" + focusState();
        }
        return reply + (detail_.empty() ? "" : " " + detail_);
    }
    if(verb == "quit") {
        quit_ = true;
        return "ok";
    }
    // "drain" before closing the video, "resume W H" once it is open again.
    // Between the two the scaler sends a size no video mode uses, so the
    // firmware's video sender has nothing left in it when the stream closes.
    if(verb == "drain") {
        if(state_ != State::Ready) return "error not ready";
        if(!streaming_) return "error the camera is not streaming";
        try {
            camera_.scaler(core::kDrainWidth, core::kDrainHeight);
        } catch(const std::exception& e) {
            return std::string("error ") + e.what();
        }
        drained_ = true;
        drainedAt_ = clock_.monotonic();
        streaming_ = false;
        autofocus_.pause();
        emit("stream", {{"state", "stopped"}, {"reason", "drained"}});
        return "ok";
    }
    if(verb == "resume") {
        int w = 0, h = 0;
        if(std::sscanf(line.c_str(), "resume %d %d", &w, &h) != 2 || !core::isVideoSize(w, h))
            return "error resume takes a video size: 3840 2160, 2560 1440, 1920 1080 or 1280 720";
        if(state_ != State::Ready) return "error not ready";
        try {
            camera_.scaler(w, h);
        } catch(const std::exception& e) {
            return std::string("error ") + e.what();
        }
        // The client knows the video is open; the frames need not be waited for.
        drained_ = false;
        streaming_ = true;
        streamSince_ = lastFrameAt_ = clock_.monotonic();
        lastFrames_ = camera_.telemetry().frames;
        settingsSent_ = false;
        emit("stream", {{"state", "started"}, {"reason", "resumed"}, {"size", std::to_string(w) + "x" + std::to_string(h)}});
        return "ok";
    }
    const auto parsed = core::parseControl(line);
    if(!parsed.error.empty()) return "error " + parsed.error;
    if(parsed.request) {
        if(state_ != State::Ready) return "error not ready";
        const auto group = core::settingGroup(*parsed.request);
        if(!group.empty()) settings_[group] = *parsed.request;
        if(!streaming_) {
            // Remembered, and sent when the stream starts. A one-off action
            // has nothing to remember and nothing to act on.
            if(group.empty()) return "error the camera is not streaming";
            emit("command", {{"control", core::describe(*parsed.request)}, {"deferred", "1"}});
            return "ok";
        }
        try {
            if(!focusByHost(*parsed.request)) camera_.apply(*parsed.request);
            emit("command", {{"control", core::describe(*parsed.request)}});
            return "ok";
        } catch(const std::exception& e) {
            return std::string("error ") + e.what();
        }
    }
    return "error unknown command";
}

// Under host autofocus the focus requests are the service's to carry out:
// "auto" and a tapped area start a search here, and a manual position ends
// one before it goes to the camera. Returns true if nothing is left to send.
bool Service::focusByHost(const core::ControlRequest& r) {
    if(!hostFocus_) return false;
    switch(r.kind) {
        case core::ControlKind::AutoFocus:
            autofocus_.focusCentre();
            return true;
        case core::ControlKind::FocusRegion: {
            // A tap aims autofocus; it also ends manual focus.
            core::ControlRequest automatic;
            automatic.kind = core::ControlKind::AutoFocus;
            settings_["focus"] = automatic;
            autofocus_.focusArea(static_cast<double>(r.a) / core::kSensorWidth, static_cast<double>(r.b) / core::kSensorHeight,
                                 static_cast<double>(r.a + r.c) / core::kSensorWidth, static_cast<double>(r.b + r.d) / core::kSensorHeight);
            return true;
        }
        case core::ControlKind::ManualFocus:
            autofocus_.pause();
            return false;
        default:
            return false;
    }
}

std::string Service::focusState() const {
    const auto it = settings_.find("focus");
    if(it != settings_.end() && it->second.kind == core::ControlKind::ManualFocus) return "manual";
    if(hostFocus_) return autofocus_.active() ? autofocus_.state() : "idle";
    return it != settings_.end() ? "firmware" : "off";
}

// Frames arriving means the sensor is running. The settings go out once the
// stream has flowed for a moment, and again after every restart.
void Service::trackStream() {
    const double now = clock_.monotonic();
    const long frames = camera_.telemetry().frames;
    if(drained_) {
        // The sensor can keep running after a drained close: the sender does
        // not act on the close while it has nothing to send. So frames say
        // nothing here, until the client speaks or has been silent too long.
        lastFrames_ = frames;
        if(now - drainedAt_ < core::kDrainHoldSeconds) return;
        drained_ = false;
    }
    if(frames > lastFrames_) {
        lastFrames_ = frames;
        lastFrameAt_ = now;
        if(!streaming_) {
            streaming_ = true;
            streamSince_ = now;
            settingsSent_ = false;
            emit("stream", {{"state", "started"}});
        }
    } else if(streaming_ && now - lastFrameAt_ >= 1.0) {
        streaming_ = false;
        autofocus_.pause();
        emit("stream", {{"state", "stopped"}});
    }
    if(streaming_) autofocus_.tick(now);
    if(streaming_ && !settingsSent_ && now - streamSince_ >= 1.0) {
        settingsSent_ = true;
        applySettings();
    }
}

void Service::applySettings() {
    for(const auto& [group, request] : settings_) {
        try {
            if(hostFocus_ && request.kind == core::ControlKind::AutoFocus) {
                // Back to the position held before, then a look around it.
                autofocus_.resume();
            } else {
                camera_.apply(request);
            }
            emit("command", {{"control", core::describe(request)}, {"replayed", "1"}});
        } catch(const std::exception& e) {
            emit("command_failed", {{"control", core::describe(request)}, {"detail", e.what()}});
        }
    }
}

// The camera must be on its flash firmware (or in the bootloader) and have
// stayed there: a device seen mid-reboot answers once and vanishes.
bool Service::awaitBootable(const ServiceConfig& cfg) {
    const double t0 = clock_.monotonic();
    double since = -1;
    Personality last = Personality::Absent;
    bool first = true;
    double orphanSince = -1;
    while(clock_.monotonic() - t0 < cfg.flashDeadline) {
        serve();
        if(quit_ || clock_.stopRequested()) return false;
        const auto state = bus_.probe();
        const auto p = state.personality;
        if(first || p != last) {
            emit("bus", {{"personality", core::name(p)}});
            last = p;
            first = false;
            since = p == Personality::Flash ? clock_.monotonic() : -1;
            orphanSince = p == Personality::RamOpal ? clock_.monotonic() : -1;
        }
        if(cfg.reclaim && orphanSince >= 0 && clock_.monotonic() - orphanSince >= cfg.reclaimAfter) {
            orphanSince = -1;  // once per sighting
            const bool sent = bus_.resetToBootloader();
            emit("reclaim", {{"sent", sent ? "1" : "0"}});
        }
        // The system's own count of the time on the bus, where it has one:
        // a camera that was already resting is then booted without delay.
        const double age = state.connectedSeconds >= 0 ? state.connectedSeconds : clock_.monotonic() - since;
        if(since >= 0 && age >= cfg.flashDwell) return true;
        clock_.sleep(cfg.pollInterval);
    }
    return false;
}

Outcome Service::run(const ServiceConfig& cfg) {
    auto fields = core::describe(cfg.graph);
    fields["mode"] = "service";
    emit("service_start", fields);
    auto end = [&](Outcome o, const std::string& detail) {
        state_ = State::Ended;
        detail_ = detail;
        camera_.close();
        emit("outcome", {{"outcome", core::name(o)}, {"detail", detail}});
        return o;
    };

    auto sink = [this](const std::string& line) {
        sensorLinkErrors_ += core::countSensorLinkErrors(line);
        emit("log", {{"line", line}});
    };

    // Autofocus is a standing setting from the start, whoever carries it out:
    // the host's search, or the firmware's built-in loop, which has to be
    // switched on (left alone, the lens sits at its default position).
    hostFocus_ = cfg.graph.control && cfg.graph.autofocus == core::Autofocus::Host;
    if(cfg.graph.control && (cfg.graph.autofocus == core::Autofocus::Host || cfg.graph.autofocus == core::Autofocus::Builtin)) {
        core::ControlRequest autofocus;
        autofocus.kind = core::ControlKind::AutoFocus;
        settings_["focus"] = autofocus;
    }

    std::string lastError = "camera never reached its flash firmware";
    bool booted = false;
    for(int attempt = 1; attempt <= cfg.bootAttempts && !booted; attempt++) {
        state_ = State::Waiting;
        if(!awaitBootable(cfg)) {
            if(quit_ || clock_.stopRequested()) return end(Outcome::Interrupted, "");
            return end(Outcome::Refused, lastError);
        }
        state_ = State::Booting;
        const double t0 = clock_.monotonic();
        try {
            camera_.boot(cfg.graph, sink);
            booted = true;
            emit("boot_ok", {{"attempt", std::to_string(attempt)}, {"seconds", std::to_string(clock_.monotonic() - t0)}});
        } catch(const std::exception& e) {
            lastError = e.what();
            camera_.close();
            emit("boot_failed", {{"attempt", std::to_string(attempt)}, {"detail", lastError}});
        }
    }
    if(!booted) return end(Outcome::BootFailed, lastError);

    // Nobody may ask for the stream until the firmware has settled.
    state_ = State::Settling;
    const double settleUntil = clock_.monotonic() + cfg.settleSeconds;
    double checkedAt = -1e9;
    for(;;) {
        // A focus search works frame by frame; everything else keeps its pace.
        if(clock_.monotonic() - checkedAt < cfg.pollInterval) {
            if(state_ == State::Ready) trackStream();
            clock_.sleep(Autofocus::kFastTick);
            continue;
        }
        checkedAt = clock_.monotonic();
        serve();
        if(quit_ || clock_.stopRequested()) return end(Outcome::Interrupted, "");
        if(bus_.probe().personality != Personality::RamOpal) return end(Outcome::DeviceLost, "");
        if(!camera_.linkAlive()) return end(Outcome::HostLinkLost, "");
        if(state_ == State::Settling && clock_.monotonic() >= settleUntil) {
            state_ = State::Ready;
            emit("ready");
        }
        if(state_ == State::Ready) {
            trackStream();
            // A sensor link that stays dead poisons the next stream start.
            // End the session now, while nobody is waiting for a picture;
            // the client starts a fresh one.
            if(sensorLink_.feed(clock_.monotonic(), sensorLinkErrors_.load(), streaming_)) return end(Outcome::SensorLinkLost, "MIPI errors continue with no frames");
        }
        clock_.sleep(autofocus_.searching() ? Autofocus::kFastTick : cfg.pollInterval);
    }
}

}  // namespace opalctl::app
