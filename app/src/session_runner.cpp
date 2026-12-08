#include "opalctl/app/session_runner.hpp"

#include "opalctl/app/autofocus.hpp"

#include <cstdio>
#include <mutex>
#include <memory>
#include <stdexcept>
#include <vector>

namespace opalctl::app {

using core::Outcome;
using core::Personality;

namespace {
std::string num(double v) {
    char b[32];
    std::snprintf(b, sizeof b, "%.2f", v);
    return b;
}
}  // namespace

void SessionRunner::emit(const std::string& kind, std::map<std::string, std::string> fields) {
    recorder_.record(core::Event{clock_.wall(), kind, std::move(fields)});
}

bool SessionRunner::awaitFlash(double deadlineSeconds) {
    const double t0 = clock_.monotonic();
    Personality last = Personality::Absent;
    bool first = true;
    while(clock_.monotonic() - t0 < deadlineSeconds && !clock_.stopRequested()) {
        const auto s = bus_.probe();
        if(first || s.personality != last) {
            emit("bus", {{"personality", core::name(s.personality)}, {"speed_mbps", std::to_string(s.speedMbps)}});
            last = s.personality;
            first = false;
        }
        if(s.personality == Personality::Flash) return true;
        clock_.sleep(0.5);
    }
    return false;
}

namespace {
std::map<std::string, std::string> busFields(const core::BusState& b) {
    return {{"personality", core::name(b.personality)}, {"speed_mbps", std::to_string(b.speedMbps)}};
}
}  // namespace

SessionReport SessionRunner::finish(SessionReport r) {
    std::map<std::string, std::string> f{
        {"outcome", core::name(r.outcome)},
        {"detail", r.detail},
        {"boot_seconds", num(r.bootSeconds)},
        {"time_to_first_frame", num(r.timeToFirstFrame)},
        {"streamed_seconds", num(r.streamedSeconds)},
        {"video_frames", std::to_string(r.videoFrames)},
        {"preview_frames", std::to_string(r.previewFrames)},
        {"mean_luma", num(r.meanLuma)},
        {"mean_sharpness", num(r.meanSharpness)},
        {"sharpness_spread", num(r.sharpnessSpread)},
    };
    for(const auto& [k, v] : r.logMarks) f["log_" + k] = std::to_string(v);
    emit("outcome", f);
    return r;
}

SessionReport SessionRunner::run(const SessionConfig& cfg) {
    SessionReport r;
    auto fields = core::describe(cfg.graph);
    fields["seconds"] = num(cfg.seconds);
    fields["mode"] = "hybrid";
    emit("session_start", fields);

    // Only boot from the camera's own resting states. A RAM personality means
    // another host program owns the camera; taking it would break that program.
    const auto before = bus_.probe();
    emit("bus", busFields(before));
    if(before.personality != Personality::Flash && before.personality != Personality::Bootloader) {
        r.outcome = Outcome::Refused;
        r.detail = std::string("camera is ") + core::name(before.personality);
        return finish(r);
    }

    // A camera that has only just arrived on its own firmware must rest
    // before it is booted (core::kFlashRestSeconds). The system's count of
    // the time on the bus says how much of that is left.
    if(before.personality == Personality::Flash) {
        double left = core::restRemaining(before.connectedSeconds, cfg.flashRest);
        if(left > 0) emit("rest", {{"seconds", num(left)}});
        while(left > 0 && !clock_.stopRequested()) {
            const double step = left < cfg.pollInterval ? left : cfg.pollInterval;
            clock_.sleep(step);
            left -= step;
        }
        if(clock_.stopRequested()) {
            r.outcome = Outcome::Interrupted;
            return finish(r);
        }
    }

    // Firmware console lines arrive on the adapter's thread.
    auto logMutex = std::make_shared<std::mutex>();
    auto marks = std::make_shared<std::map<std::string, int>>();
    auto sink = [this, logMutex, marks](const std::string& line) {
        const auto mark = core::classifyLog(line);
        std::lock_guard<std::mutex> lock(*logMutex);
        if(mark != core::LogMark::None) (*marks)[core::name(mark)]++;
        emit("log", {{"line", line}});
    };

    const double bootStart = clock_.monotonic();
    std::string bootError;
    try {
        camera_.boot(cfg.graph, sink);
    } catch(const std::exception& e) {
        bootError = e.what();
    }
    if(!bootError.empty()) {
        camera_.close();
        std::lock_guard<std::mutex> lock(*logMutex);
        r.outcome = Outcome::BootFailed;
        r.detail = bootError;
        r.logMarks = *marks;
        return finish(r);
    }
    r.bootSeconds = clock_.monotonic() - bootStart;
    emit("boot_ok", {{"seconds", num(r.bootSeconds)}});

    r = stream(cfg, r, Personality::RamOpal, true);
    {
        std::lock_guard<std::mutex> lock(*logMutex);
        r.logMarks = *marks;
    }
    return finish(r);
}

SessionReport SessionRunner::observe(const SessionConfig& cfg) {
    SessionReport r;
    emit("session_start", {{"mode", "flash"}, {"seconds", num(cfg.seconds)}});
    const auto before = bus_.probe();
    emit("bus", busFields(before));
    if(before.personality != Personality::Flash) {
        r.outcome = Outcome::Refused;
        r.detail = std::string("camera is ") + core::name(before.personality);
        return finish(r);
    }
    return finish(stream(cfg, r, Personality::Flash, false));
}

// The streaming phase shared by both modes: open the video device, supervise,
// measure, close. The caller records the outcome.
SessionReport SessionRunner::stream(const SessionConfig& cfg, SessionReport r, Personality expected, bool cameraOpen) {
    std::vector<double> sharp;
    double lumaSum = 0;
    auto end = [&](Outcome o, const std::string& detail) {
        if(cameraOpen) r.previewFrames = camera_.previewFrames();
        video_.stop();
        if(cameraOpen) camera_.close();
        r.outcome = o;
        r.detail = detail;
        if(!sharp.empty()) {
            double sum = 0;
            for(double v : sharp) sum += v;
            r.meanSharpness = sum / sharp.size();
            r.meanLuma = lumaSum / sharp.size();
            r.sharpnessSpread = core::relativeSpread(sharp.data(), static_cast<int>(sharp.size()));
        }
        return r;
    };

    // The UVC interface appears a moment after the personality does.
    std::optional<std::string> node;
    const double nodeStart = clock_.monotonic();
    while(!(node = video_.findNode())) {
        if(clock_.stopRequested()) return end(Outcome::Interrupted, "before video node");
        if(clock_.monotonic() - nodeStart >= cfg.videoNodeDeadline) return end(Outcome::NoVideoNode, "");
        clock_.sleep(cfg.pollInterval);
    }
    // Stream-on is what starts the sensor; asking for it while the firmware
    // is still bringing its graph up can kill the device.
    if(cameraOpen && cfg.videoOpenDelay > 0) {
        const double until = clock_.monotonic() + cfg.videoOpenDelay;
        while(clock_.monotonic() < until) {
            if(clock_.stopRequested()) return end(Outcome::Interrupted, "before video open");
            if(bus_.probe().personality != expected) return end(Outcome::DeviceLost, "before video open");
            clock_.sleep(cfg.pollInterval);
        }
    }
    try {
        video_.start(*node);
    } catch(const std::exception& e) {
        return end(Outcome::NoVideoNode, e.what());
    }
    emit("video_open", {{"node", *node}, {"delay", num(cfg.videoOpenDelay)}});

    const double streamStart = clock_.monotonic();
    auto monitorCfg = cfg.monitor;
    monitorCfg.expected = expected;
    core::SessionMonitor monitor(monitorCfg, streamStart);
    bool announced = false;
    // The firmware drops controls sent before the sensor streams, and its
    // built-in autofocus stays off until asked for: switch it on one second
    // into the stream, as the service does.
    const bool hostFocus = cfg.graph.autofocus == core::Autofocus::Host;
    bool autofocusDue = cameraOpen && cfg.graph.control && (hostFocus || cfg.graph.autofocus == core::Autofocus::Builtin);
    Autofocus autofocus(camera_, [this](const std::string& kind, std::map<std::string, std::string> fields) { emit(kind, std::move(fields)); });
    double sampledAt = -1e9;
    double lastImage = streamStart;
    for(;;) {
        const double now = clock_.monotonic();
        // A focus search works frame by frame; supervision keeps its pace.
        if(now - sampledAt < cfg.pollInterval) {
            autofocus.tick(now);
            clock_.sleep(Autofocus::kFastTick);
            continue;
        }
        sampledAt = now;
        core::Sample s;
        s.t = now;
        s.personality = bus_.probe().personality;
        s.linkAlive = cameraOpen ? camera_.linkAlive() : true;
        s.videoFrames = video_.frames();
        r.videoFrames = s.videoFrames;

        const auto verdict = monitor.feed(s);
        if(monitor.streaming() && !announced) {
            announced = true;
            r.timeToFirstFrame = monitor.timeToFirstFrame();
            emit("first_frame", {{"seconds", num(r.timeToFirstFrame)}});
        }
        if(monitor.streaming()) r.streamedSeconds = now - streamStart - r.timeToFirstFrame;
        if(autofocusDue && monitor.streaming() && r.streamedSeconds >= 1.0) {
            autofocusDue = false;
            try {
                core::ControlRequest request;
                request.kind = core::ControlKind::AutoFocus;
                if(hostFocus) {
                    autofocus.focusCentre();
                } else {
                    camera_.apply(request);
                }
                emit("command", {{"control", core::describe(request)}});
            } catch(const std::exception& e) {
                emit("command_failed", {{"detail", e.what()}});
            }
        }
        autofocus.tick(now);
        // One image measurement a second, skipping the first two seconds
        // while exposure and focus settle.
        if(monitor.streaming() && now - lastImage >= 1.0) {
            lastImage = now;
            const auto img = video_.imageStats();
            if(img.sharpness >= 0) {
                std::map<std::string, std::string> fields{{"luma", num(img.meanLuma)}, {"sharpness", num(img.sharpness)}};
                if(cameraOpen) {
                    const auto t = camera_.telemetry();
                    fields["lens"] = std::to_string(t.lensPosition);
                    fields["exposure_us"] = std::to_string(t.exposureUs);
                    fields["iso"] = std::to_string(t.iso);
                    fields["focus"] = autofocus.active() ? autofocus.state() : "-";
                }
                emit("image", fields);
                if(r.streamedSeconds >= 2.0) {
                    sharp.push_back(img.sharpness);
                    lumaSum += img.meanLuma;
                }
            }
        }
        if(verdict) return end(*verdict, "");
        if(clock_.stopRequested()) return end(Outcome::Interrupted, "");
        if(monitor.streaming() && r.streamedSeconds >= cfg.seconds) return end(Outcome::Clean, "");
        clock_.sleep(autofocus.searching() ? Autofocus::kFastTick : cfg.pollInterval);
    }
}

}  // namespace opalctl::app
