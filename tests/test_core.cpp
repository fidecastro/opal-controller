// Core and application tests with fake ports. No hardware, no depthai:
// every failure the camera has shown is replayed here in milliseconds.

#include <cstdio>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <stdexcept>
#include <string>
#include <vector>

#include "opalctl/app/service.hpp"
#include "opalctl/core/flash_package.hpp"
#include "opalctl/app/session_runner.hpp"

using namespace opalctl;
using core::Outcome;
using core::Personality;

namespace {

int failures = 0;
#define CHECK(cond)                                                     \
    do {                                                                \
        if(!(cond)) {                                                   \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); \
            failures++;                                                 \
        }                                                               \
    } while(0)

// A scripted world: time advances only when the application sleeps, and the
// camera's behaviour is a function of that time.
struct World {
    double now = 0;
    bool stop = false;
    Personality personality = Personality::Flash;
    double connectedSeconds = -1;  // what the system says; -1 = it does not say
    double bootCalledAt = -1;
    bool bootThrows = false;
    bool nodeAppears = true;
    bool link = true;
    std::function<long(double sinceVideoOpen)> frames = [](double t) { return static_cast<long>(t * 30); };
    std::function<void(World&, double sinceVideoOpen)> script = [](World&, double) {};
    std::function<double(double sinceVideoOpen)> sharpness = [](double) { return 10.0; };
    double videoOpenedAt = -1;
    std::vector<std::string> applied;
    // Frames the camera itself has produced by a given time (service tests):
    // by default it streams from t = 18 on, as if a client opened the video.
    std::function<long(double now)> cameraFrames = [](double now) { return now < 18 ? 0L : static_cast<long>((now - 18) * 30) + 1; };
    // The lens and what the picture's sharpness is at each position. With
    // no focusPeak the fake camera measures nothing (no preview pixels).
    int resets = 0;
    bool resetWorks = true;
    int lens = 153;
    double focusPeak = -1;
    double luma = 120;
    std::vector<std::string> windows;
    int bootFailures = 0;  // boots that throw before one succeeds
    std::vector<core::Event> events;
    std::vector<std::string> bootLog;
};

struct FakeCamera : ports::CameraPort {
    World& w;
    bool open = false;
    LogSink sink;  // kept so a test can make the firmware talk later
    explicit FakeCamera(World& w) : w(w) {}
    void boot(const core::GraphSpec&, LogSink sink_) override {
        sink = sink_;
        for(const auto& l : w.bootLog) sink(l);
        w.bootCalledAt = w.now;
        w.now += 8;
        if(w.bootThrows || w.bootFailures-- > 0) throw std::runtime_error("X_LINK_ERROR");
        w.personality = Personality::RamOpal;
        open = true;
    }
    std::string describeGraph(const core::GraphSpec&) override { return ""; }
    bool linkAlive() const override { return open && w.link; }
    long previewFrames() const override { return 7; }
    core::Telemetry telemetry() const override {
        const double off = (w.lens - w.focusPeak) / 25.0;
        return {w.cameraFrames(w.now), w.lens, 24992, 868, w.focusPeak < 0 ? -1.0 : 6.0 / (1.0 + off * off), w.luma};
    }
    void apply(const core::ControlRequest& r) override {
        if(r.kind == core::ControlKind::ManualFocus) w.lens = r.a;
        w.applied.push_back(core::describe(r));
    }
    void scaler(int width, int height) override { w.applied.push_back("scaler " + std::to_string(width) + "x" + std::to_string(height)); }
    void setFocusWindow(double x0, double y0, double x1, double y1) override {
        char b[64];
        std::snprintf(b, sizeof b, "%.2f %.2f %.2f %.2f", x0, y0, x1, y1);
        w.windows.push_back(b);
    }
    void close() override {
        open = false;
        w.personality = Personality::Flash;
    }
};
struct FakeBus : ports::BusPort {
    World& w;
    explicit FakeBus(World& w) : w(w) {}
    core::BusState probe() override { return {w.personality, 5000, "4-1", w.connectedSeconds}; }
    bool resetToBootloader() override {
        w.resets++;
        if(w.resetWorks) w.personality = Personality::Flash;
        return true;
    }
};
struct FakeVideo : ports::VideoPort {
    World& w;
    explicit FakeVideo(World& w) : w(w) {}
    std::optional<std::string> findNode() override { return w.nodeAppears ? std::optional<std::string>("/dev/video0") : std::nullopt; }
    void start(const std::string&) override { w.videoOpenedAt = w.now; }
    long frames() const override { return w.videoOpenedAt < 0 ? 0 : w.frames(w.now - w.videoOpenedAt); }
    core::ImageStats imageStats() const override { return {120, w.sharpness(w.now - w.videoOpenedAt)}; }
    void stop() override {}
};
struct FakeRecorder : ports::RecorderPort {
    World& w;
    explicit FakeRecorder(World& w) : w(w) {}
    void record(const core::Event& e) override { w.events.push_back(e); }
};
struct FakeClock : ports::ClockPort {
    World& w;
    explicit FakeClock(World& w) : w(w) {}
    double monotonic() override { return w.now; }
    double wall() override { return 1000 + w.now; }
    void sleep(double s) override {
        w.now += s;
        if(w.videoOpenedAt >= 0) w.script(w, w.now - w.videoOpenedAt);
    }
    bool stopRequested() override { return w.stop; }
};

app::SessionReport runWorld(World& w, double seconds = 30) {
    FakeCamera cam(w);
    FakeBus bus(w);
    FakeVideo video(w);
    FakeRecorder rec(w);
    FakeClock clock(w);
    app::SessionRunner runner(cam, bus, video, rec, clock);
    app::SessionConfig cfg;
    cfg.seconds = seconds;
    return runner.run(cfg);
}

void testClassification() {
    CHECK(core::classify(0xF63D, 0x0410) == Personality::Flash);
    CHECK(core::classify(0xF63C, 0x0100) == Personality::Bootloader);
    CHECK(core::classify(0xF63B, 0x0410) == Personality::RamOpal);
    CHECK(core::classify(0xF63B, 0x0100) == Personality::RamStock);
    CHECK(core::classify(0xF63B, 0x0110) == Personality::RamStock);
    CHECK(core::classify(0x1234, 0) == Personality::Absent);

    CHECK(core::classifyLog("PRINT:LeonMss: MIPI timeout") == core::LogMark::MipiTimeout);
    CHECK(core::classifyLog("MIPI Start /dev/mipi4 lanes 4") == core::LogMark::MipiStart);
    CHECK(core::classifyLog("MIPI DPHY 4 error, stat 0x30") == core::LogMark::MipiError);
    CHECK(core::classifyLog("Fatal error ... 'Node' '324'") == core::LogMark::Fatal);
    CHECK(core::classifyLog("Starting camera 0") == core::LogMark::None);
}

void testControlParsing() {
    using core::ControlKind;
    auto p = core::parseControl("focus 0");
    CHECK(p.request && p.request->kind == ControlKind::ManualFocus && p.request->a == 0);
    CHECK(core::parseControl("focus auto").request->kind == ControlKind::AutoFocus);
    CHECK(core::parseControl("autofocus").request->kind == ControlKind::AutoFocus);
    CHECK(core::parseControl("wb 1000").request->a == 1000);
    CHECK(core::parseControl("wb 12000").request->kind == ControlKind::ManualWhiteBalance);
    CHECK(core::parseControl("wb auto").request->kind == ControlKind::AutoWhiteBalance);
    CHECK(core::parseControl("effect off").request->name == "off");
    CHECK(core::parseControl("scene face_priority").request->kind == ControlKind::Scene);
    auto region = core::parseControl("ae-region 1 2 3 4");
    CHECK(region.request && region.request->a == 1 && region.request->d == 4);

    // Ours, but wrong: an error, never a request.
    for(const char* bad : {"focus", "focus 256", "focus -1", "focus 12x", "focus 1 2", "wb 999", "wb 12001", "wb warm", "effect", "effect nope",
                           "scene off extra", "af-region 1 2 3", "af-region 1 2 0 4", "ae-region a b c d", "ae-region 1 2 3 70000", "autofocus now"}) {
        const auto r = core::parseControl(bad);
        CHECK(!r.request && !r.error.empty());
    }
    // Not ours at all: neither.
    for(const char* other : {"status", "quit", "", "FOCUS 3"}) {
        const auto r = core::parseControl(other);
        CHECK(!r.request && r.error.empty());
    }
    // Every name the core offers round-trips through its own text form.
    for(const auto& n : core::effectNames()) CHECK(core::describe(*core::parseControl("effect " + n).request) == "effect " + n);
    for(const auto& n : core::sceneNames()) CHECK(core::describe(*core::parseControl("scene " + n).request) == "scene " + n);
    CHECK(core::effectNames().front() == "off" && core::sceneNames().front() == "off");
}

void testJson() {
    core::Event e{12.5, "log", {{"line", "a \"b\"\n\x01"}}};
    CHECK(core::toJsonLine(e) == "{\"t\":12.500,\"kind\":\"log\",\"line\":\"a \\\"b\\\"\\n\\u0001\"}");
}

void testCleanSession() {
    World w;
    w.bootLog = {"MIPI Start /dev/mipi4 lanes 4", "MIPI timeout", "MIPI timeout"};
    const auto r = runWorld(w, 30);
    CHECK(r.outcome == Outcome::Clean);
    CHECK(r.bootSeconds == 8);
    CHECK(r.timeToFirstFrame >= 0 && r.timeToFirstFrame < 1);
    CHECK(r.streamedSeconds >= 30);
    CHECK(r.videoFrames > 800);
    CHECK(r.previewFrames == 7);
    CHECK(r.logMarks.at("mipi_timeout") == 2);
    CHECK(r.logMarks.at("mipi_start") == 1);
    CHECK(w.events.back().kind == "outcome");
    CHECK(w.personality == Personality::Flash);  // session was closed
}

void testACameraThatHasJustArrivedIsRestedBeforeTheBoot() {
    CHECK(core::restRemaining(-1) == 0);   // the system does not say
    CHECK(core::restRemaining(4) == 8);
    CHECK(core::restRemaining(12) == 0);
    CHECK(core::restRemaining(300) == 0);

    // Four seconds on its own firmware: the boot waits for the other eight.
    World fresh;
    fresh.connectedSeconds = 4;
    CHECK(runWorld(fresh).outcome == Outcome::Clean);
    CHECK(fresh.bootCalledAt >= 8 && fresh.bootCalledAt < 8.5);
    bool recorded = false;
    for(const auto& e : fresh.events) recorded = recorded || e.kind == "rest";
    CHECK(recorded);

    // A camera that was already resting is booted at once.
    World rested;
    rested.connectedSeconds = 60;
    CHECK(runWorld(rested).outcome == Outcome::Clean);
    CHECK(rested.bootCalledAt == 0);

    // Stopped during the rest: nothing is booted.
    World stopped;
    stopped.connectedSeconds = 0;
    stopped.stop = true;
    CHECK(runWorld(stopped).outcome == Outcome::Interrupted);
    CHECK(stopped.bootCalledAt < 0);
}

void testRefusesWhenAnotherHostHoldsTheCamera() {
    World w;
    w.personality = Personality::RamStock;
    const auto r = runWorld(w);
    CHECK(r.outcome == Outcome::Refused);
    CHECK(w.personality == Personality::RamStock);  // untouched
}

void testBootFailure() {
    World w;
    w.bootThrows = true;
    const auto r = runWorld(w);
    CHECK(r.outcome == Outcome::BootFailed);
    CHECK(r.detail == "X_LINK_ERROR");
}

void testNoVideoNode() {
    World w;
    w.nodeAppears = false;
    CHECK(runWorld(w).outcome == Outcome::NoVideoNode);
}

void testSensorNeverProduces() {
    World w;
    w.frames = [](double) { return 0L; };
    const auto r = runWorld(w);
    CHECK(r.outcome == Outcome::NoFrames);
    CHECK(r.timeToFirstFrame < 0);
}

// The dies-young pattern: streams ~11 s, then drops off the bus.
void testDiesYoung() {
    World w;
    w.script = [](World& w, double t) {
        if(t >= 11) w.personality = Personality::Bootloader;
    };
    const auto r = runWorld(w, 60);
    CHECK(r.outcome == Outcome::DeviceLost);
    CHECK(r.streamedSeconds > 10 && r.streamedSeconds < 12);
}

void testSilentStall() {
    World w;
    w.frames = [](double t) { return static_cast<long>((t < 4 ? t : 4) * 30); };
    const auto r = runWorld(w, 60);
    CHECK(r.outcome == Outcome::Stalled);
    CHECK(r.videoFrames == 120);
}

// Node-324 style: the control link dies while the device keeps streaming.
void testHostLinkLost() {
    World w;
    w.script = [](World& w, double t) {
        if(t >= 3) w.link = false;
    };
    CHECK(runWorld(w, 60).outcome == Outcome::HostLinkLost);
}

// A hunting lens shows as sharpness that keeps moving; a settled one does not.
void testSharpnessSpread() {
    World steady;
    const auto a = runWorld(steady, 30);
    CHECK(a.meanSharpness == 10 && a.sharpnessSpread == 0 && a.meanLuma == 120);

    World hunting;
    hunting.sharpness = [](double t) { return static_cast<long>(t) % 2 ? 6.0 : 14.0; };
    const auto b = runWorld(hunting, 30);
    CHECK(b.sharpnessSpread > 0.3);
}

// Watching the shipped firmware: no boot, camera stays on flash throughout.
void testObserveFlash() {
    World w;
    FakeCamera cam(w);
    FakeBus bus(w);
    FakeVideo video(w);
    FakeRecorder rec(w);
    FakeClock clock(w);
    app::SessionRunner runner(cam, bus, video, rec, clock);
    app::SessionConfig cfg;
    cfg.seconds = 20;
    const auto r = runner.observe(cfg);
    CHECK(r.outcome == Outcome::Clean);
    CHECK(r.bootSeconds < 0);
    CHECK(!cam.open && w.personality == Personality::Flash);

    w.personality = Personality::RamStock;
    CHECK(runner.observe(cfg).outcome == Outcome::Refused);
}

// Stream-on too soon after boot kills the firmware: the video device must
// stay closed for the settle time, and the session must still be watched
// for a device that leaves during the wait.
void testVideoWaitsForTheFirmwareToSettle() {
    World w;
    const auto r = runWorld(w, 10);
    CHECK(r.outcome == Outcome::Clean);
    CHECK(w.videoOpenedAt >= 8 + core::kStreamOnSettleSeconds);  // boot took 8 s

    World gone;
    gone.personality = Personality::Flash;
    FakeCamera cam(gone);
    FakeBus bus(gone);
    FakeVideo video(gone);
    FakeRecorder rec(gone);
    struct DroppingClock : FakeClock {
        using FakeClock::FakeClock;
        void sleep(double s) override {
            w.now += s;
            if(w.now >= 10) w.personality = Personality::Bootloader;  // 2 s into the wait
        }
    } clock(gone);
    app::SessionRunner runner(cam, bus, video, rec, clock);
    const auto lost = runner.run(app::SessionConfig{});
    CHECK(lost.outcome == Outcome::DeviceLost);
    CHECK(gone.videoOpenedAt < 0);  // never opened
}

// ---- the service --------------------------------------------------------

struct FakeCommands : ports::CommandPort {
    // (time, request) pairs to deliver once the clock reaches them.
    std::vector<std::pair<double, std::string>> script;
    std::vector<std::string> replies;
    World& w;
    explicit FakeCommands(World& w) : w(w) {}
    void poll(const Handler& handler) override {
        while(!script.empty() && script.front().first <= w.now) {
            replies.push_back(handler(script.front().second));
            script.erase(script.begin());
        }
    }
};

struct ServiceRig {
    World w;
    FakeCamera cam{w};
    FakeBus bus{w};
    FakeRecorder rec{w};
    FakeClock clock{w};
    FakeCommands commands{w};
    // Most service tests are about the protocol, not about focusing: they
    // use the firmware's autofocus, where "focus auto" is simply relayed.
    core::Autofocus autofocus = core::Autofocus::Builtin;
    bool reclaim = false;
    double flashDwell = 3;  // the timelines in these tests were written for 3 s
    core::Outcome run() {
        app::Service service(cam, bus, commands, rec, clock);
        app::ServiceConfig cfg;
        cfg.flashDwell = flashDwell;
        cfg.graph.autofocus = autofocus;
        cfg.reclaim = reclaim;
        return service.run(cfg);
    }
};

// The camera must have been on its own firmware for the dwell time before it
// is booted: firmware booted sooner dies three seconds later.
void testServiceBootsARestingCameraAtOnceAndAFreshOneLater() {
    {
        ServiceRig r;  // the system says the camera has been there a minute
        r.flashDwell = 12;
        r.w.connectedSeconds = 60;
        r.commands.script = {{15, "status"}, {16, "quit"}};  // boot 8 s + settle 6 s
        CHECK(r.run() == Outcome::Interrupted);
        CHECK(r.commands.replies[0].rfind("ok ready", 0) == 0);
    }
    {
        ServiceRig r;  // the system does not say: wait the dwell out from first sight
        r.flashDwell = 12;
        r.commands.script = {{15, "status"}, {27, "status"}, {28, "quit"}};
        CHECK(r.run() == Outcome::Interrupted);
        CHECK(r.commands.replies[0].rfind("ok ready", 0) != 0);  // 12 + 8 + 6 = 26
        CHECK(r.commands.replies[1].rfind("ok ready", 0) == 0);
    }
}

void testServiceBootsSettlesAndTakesCommands() {
    ServiceRig r;
    // flash dwell 3 s, boot 8 s, settle 6 s: ready at about t = 17.
    r.commands.script = {{1, "status"},    {12, "status"},  {12, "focus 140"},      {20, "status"}, {20, "focus 140"},
                         {21, "focus 999"}, {22, "autofocus"}, {22, "wb 4200"},       {22, "wb auto"}, {22, "effect mono"},
                         {22, "scene night"}, {22, "af-region 100 200 300 400"}, {22, "ae-region 0 0 64 64"}, {22, "effect sparkle"},
                         {23, "bogus"},     {24, "quit"}};
    CHECK(r.run() == Outcome::Interrupted);
    const auto& a = r.commands.replies;
    CHECK(a.size() == 16);
    CHECK(a[0] == "ok waiting");
    CHECK(a[1] == "ok settling");
    CHECK(a[2] == "error not ready");  // no commands before the firmware settles
    CHECK(a[3].rfind("ok ready streaming=1 frames=", 0) == 0 && a[3].find("lens=153 exposure_us=24992 iso=868 focus=firmware") != std::string::npos);
    CHECK(a[4] == "ok");
    CHECK(a[5] == "error focus takes 0..255 or auto");
    for(int i = 6; i <= 12; i++) CHECK(a[i] == "ok");
    CHECK(a[13] == "error unknown effect");
    CHECK(a[14] == "error unknown command");
    CHECK(a[15] == "ok");
    // The stream starts at t = 18; a second later the service switches the
    // built-in autofocus on by itself. Everything after is sent as it arrives.
    const std::vector<std::string> want{"focus auto", "focus 140", "focus auto", "wb 4200", "wb auto", "effect mono", "scene night", "af-region 100 200 300 400", "ae-region 0 0 64 64"};
    CHECK(r.w.applied == want);
    CHECK(r.w.personality == Personality::Flash);  // camera released on the way out
}

// Controls that arrive while nothing is streaming would be dropped by the
// firmware, so they are kept and sent when the stream starts - and sent
// again when it restarts, the latest request per setting.
void testServiceHoldsSettingsUntilTheStreamRuns() {
    ServiceRig r;
    // Ready at about 17. Streams 30..40, stops, streams again from 50.
    r.w.cameraFrames = [](double now) {
        if(now < 30) return 0L;
        if(now < 40) return static_cast<long>((now - 30) * 30) + 1;
        if(now < 50) return 301L;
        return 301L + static_cast<long>((now - 50) * 30) + 1;
    };
    r.commands.script = {{20, "focus 120"}, {21, "wb 5000"}, {22, "focus 90"}, {23, "af-region 1 2 3 4"}, {24, "status"},
                         {35, "effect mono"}, {45, "wb auto"}, {60, "quit"}};
    CHECK(r.run() == Outcome::Interrupted);
    const auto& a = r.commands.replies;
    CHECK(a[0] == "ok" && a[1] == "ok" && a[2] == "ok");            // accepted, held
    CHECK(a[3] == "error the camera is not streaming");              // a one-off cannot be held
    CHECK(a[4].rfind("ok ready streaming=0", 0) == 0);
    const std::vector<std::string> want{
        "focus 90", "wb 5000",                  // first stream: latest per setting, not the superseded focus 120
        "effect mono",                           // sent live
        "effect mono", "focus 90", "wb auto",   // second stream: everything again, with the wb changed meanwhile
    };
    CHECK(r.w.applied == want);
}

// A client that is about to close the video says so first. The scaler is
// given a size no video mode uses, which empties the firmware's video
// sender; the sensor may then run on after the close, so the service
// believes the client, not the frames, until it hears the video is open.
void testAClientDrainsTheVideoSenderBeforeClosing() {
    ServiceRig r;
    // Ready at about 17. Frames from 30 on, without a pause: the sensor
    // keeps running across the drained close.
    r.w.cameraFrames = [](double now) { return now < 30 ? 0L : static_cast<long>((now - 30) * 30) + 1; };
    r.commands.script = {{20, "drain"},  {25, "wb 5000"}, {35, "drain"},        {36, "status"}, {37, "af-region 1 2 3 4"},
                         {40, "resume 640 360"}, {41, "resume 3840 2160"}, {42, "status"}, {45, "quit"}};
    CHECK(r.run() == Outcome::Interrupted);
    const auto& a = r.commands.replies;
    CHECK(a[0] == "error the camera is not streaming");   // nothing to drain yet
    CHECK(a[2] == "ok");
    CHECK(a[3].rfind("ok ready streaming=0", 0) == 0);    // frames arrive, and are not believed
    CHECK(a[4] == "error the camera is not streaming");   // a one-off has nothing to act on
    CHECK(a[5].rfind("error resume takes a video size", 0) == 0);
    CHECK(a[6] == "ok");
    CHECK(a[7].rfind("ok ready streaming=1", 0) == 0);
    const std::vector<std::string> want{
        "focus auto", "wb 5000",   // first stream: the settings
        "scaler 640x360",          // drain
        "scaler 3840x2160",        // resume
        "focus auto", "wb 5000",   // and the settings again, as after any stream start
    };
    CHECK(r.w.applied == want);
}

// A client that drained and never said the video was open again is not
// believed for ever: the frames count again after the hold.
void testADrainThatIsNeverResumedExpires() {
    ServiceRig r;
    r.w.cameraFrames = [](double now) { return now < 30 ? 0L : static_cast<long>((now - 30) * 30) + 1; };
    r.commands.script = {{35, "drain"}, {45, "status"}, {60, "status"}, {61, "quit"}};
    CHECK(r.run() == Outcome::Interrupted);
    CHECK(r.commands.replies[1].rfind("ok ready streaming=0", 0) == 0);
    CHECK(r.commands.replies[2].rfind("ok ready streaming=1", 0) == 0);
}

// ---- host autofocus: the search itself -------------------------------------

// A lens that reaches a commanded position two frames late, in front of a
// scene whose sharpness depends on where the lens is.
struct FocusSim {
    core::FocusSearch search;
    std::function<double(int lens, double t)> scene;
    double luma = 120;
    int lens = 130;
    double t = 0;
    long frame = 0;
    std::vector<int> commands;
    std::vector<std::pair<long, int>> inFlight;

    void run(double seconds) {
        const long until = frame + static_cast<long>(seconds * 30);
        while(frame < until) {
            frame++;
            t += 1.0 / 30;
            while(!inFlight.empty() && inFlight.front().first <= frame) {
                lens = inFlight.front().second;
                inFlight.erase(inFlight.begin());
            }
            const auto cmd = search.feed(core::FocusSample{t, frame, scene(lens, t), luma});
            if(cmd) {
                commands.push_back(*cmd);
                inFlight.emplace_back(frame + 2, *cmd);
            }
        }
    }
};

std::function<double(int, double)> peakAt(double peak, double height = 6.0, double width = 25.0) {
    return [=](int lens, double) {
        const double off = (lens - peak) / width;
        return height / (1.0 + off * off);
    };
}

void testFocusSweepFindsThePeakAndHolds() {
    FocusSim sim;
    sim.scene = peakAt(133);
    sim.search.sweep();
    sim.run(5);
    CHECK(sim.search.phase() == core::FocusSearch::Phase::Locked);
    CHECK(std::abs(sim.search.held() - 133) <= 2);
    CHECK(sim.lens == sim.search.held());
    const auto result = sim.search.takeResult();
    CHECK(result && std::string(result->kind) == "sweep" && result->position == sim.search.held());
    CHECK(!sim.search.takeResult());  // reported once
    // Held means held: over a minute of an unchanged scene the lens only
    // probes one small step either side, and comes back each time.
    const auto before = sim.commands.size();
    const int held = sim.search.held();
    sim.run(60);
    CHECK(sim.commands.size() > before);  // it did probe
    for(std::size_t i = before; i < sim.commands.size(); i++) CHECK(std::abs(sim.commands[i] - held) <= 3);
    CHECK(sim.search.held() == held);
    sim.run(2);
    CHECK(sim.lens == held);
    while(const auto r = sim.search.takeResult()) CHECK(!r->moved);
}

void testFocusFollowsASubjectThatMoved() {
    FocusSim sim;
    double peak = 133, height = 6;
    sim.scene = [&](int lens, double) { return peakAt(peak, height)(lens, 0); };
    sim.search.sweep();
    sim.run(10);
    const int held = sim.search.held();
    auto before = sim.commands.size();

    // Someone sits down: the picture is richer but focus is still right.
    // The lens probes and stays.
    height = 12;
    sim.run(30);
    CHECK(sim.search.held() == held);
    for(std::size_t i = before; i < sim.commands.size(); i++) CHECK(std::abs(sim.commands[i] - held) <= 3);

    // They lean in: focus really moved. The lens walks there in small steps.
    before = sim.commands.size();
    peak = 163;
    sim.run(25);
    CHECK(std::abs(sim.search.held() - 163) <= 4);
    for(std::size_t i = before + 1; i < sim.commands.size(); i++) CHECK(std::abs(sim.commands[i] - sim.commands[i - 1]) <= 6);

    // The case a sharpness alarm alone would miss: the subject changes and
    // the new picture, out of focus, happens to be about as sharp as the old
    // one in focus. The periodic probe still finds the better position.
    const double was = sim.scene(sim.search.held(), 0);
    peak = 133;
    height = was * (1.0 + std::pow((sim.search.held() - 133) / 25.0, 2));  // same sharpness at the held lens
    CHECK(std::fabs(sim.scene(sim.search.held(), 0) / was - 1.0) < 0.01);
    sim.run(40);
    CHECK(std::abs(sim.search.held() - 133) <= 4);
}

// A person is never still: sharpness jitters from frame to frame. The probe
// measures that unrest and asks more of a step before taking it, so the lens
// neither wanders when focus is right nor freezes when it is wrong.
void testFocusWithAMovingSubject() {
    FocusSim sim;
    double peak = 140;
    unsigned seed = 12345;
    const auto jitter = [&seed]() {  // deterministic, +-4%
        seed = seed * 1103515245u + 12345u;
        return 1.0 + (static_cast<int>((seed >> 16) % 801) - 400) / 10000.0;
    };
    sim.scene = [&](int lens, double) { return peakAt(peak, 8.0)(lens, 0) * jitter(); };
    sim.search.sweep();
    sim.run(8);
    CHECK(std::abs(sim.search.held() - 140) <= 6);
    // Five minutes of jitter with focus right: the lens stays near the peak.
    int worst = 0;
    for(int k = 0; k < 300; k++) {
        sim.run(1);
        worst = std::max(worst, std::abs(sim.lens - 140));
    }
    CHECK(worst <= 12);
    // Focus goes wrong by a lot: it still gets there.
    peak = 180;
    sim.run(60);
    CHECK(std::abs(sim.search.held() - 180) <= 9);
}

void testFocusSweepsAgainWhenSmallStepsCannotFindTheWayBack() {
    FocusSim sim;
    double peak = 120;
    // A narrow peak: far from it the picture is equally soft everywhere.
    sim.scene = [&](int lens, double) { return 0.5 + 6.0 * std::exp(-std::pow((lens - peak) / 8.0, 2)); };
    sim.search.sweep();
    sim.run(15);
    CHECK(std::abs(sim.search.held() - 120) <= 2);
    peak = 184;
    sim.run(25);
    CHECK(sim.search.phase() == core::FocusSearch::Phase::Locked);
    CHECK(std::abs(sim.search.held() - 184) <= 2);
}

void testFocusDoesNotSearchInTheDark() {
    FocusSim sim;
    sim.scene = peakAt(133);
    sim.search.sweep();
    sim.run(15);
    const int held = sim.search.held();
    const auto before = sim.commands.size();
    // Lights out: sharpness collapses, and that is not a reason to move.
    sim.luma = 3;
    sim.scene = [](int, double) { return 0.4; };
    sim.run(30);
    CHECK(sim.commands.size() == before && sim.search.held() == held);
    // Lights out in the middle of a search: go back, wait, search later.
    sim.luma = 120;
    sim.scene = peakAt(150);
    sim.search.sweep();
    sim.run(0.5);
    sim.luma = 3;
    sim.run(5);
    CHECK(sim.search.phase() == core::FocusSearch::Phase::Locked && sim.lens == held);
    sim.luma = 120;
    sim.run(10);
    CHECK(sim.search.phase() == core::FocusSearch::Phase::Locked && std::abs(sim.search.held() - 150) <= 2);
}

void testFocusResumesFromTheHeldPosition() {
    FocusSim sim;
    sim.scene = peakAt(133);
    sim.search.resume();  // nothing held yet: a full sweep
    sim.run(6);
    const int held = sim.search.held();
    CHECK(std::abs(held - 133) <= 2);
    sim.search.off();
    sim.lens = 130;  // the firmware's default after a stream restart
    const auto before = sim.commands.size();
    sim.run(2);
    CHECK(sim.commands.size() == before);  // off is off
    sim.search.resume();
    sim.run(3);
    CHECK(sim.commands[before] == held);  // straight back, then a look around
    CHECK(sim.search.phase() == core::FocusSearch::Phase::Locked && std::abs(sim.search.held() - held) <= 3);
    // A repeated frame number is not a new measurement.
    core::FocusSearch again;
    again.sweep();
    CHECK(again.feed(core::FocusSample{0, 1, 5, 120}).has_value());
    for(int i = 0; i < 50; i++) CHECK(!again.feed(core::FocusSample{0, 1, 5, 120}));
}

// ---- host autofocus through the service ------------------------------------

void testServiceFocusesByItself() {
    ServiceRig r;
    r.autofocus = core::Autofocus::Host;
    r.w.focusPeak = 133;
    // Ready at about 17, stream from 18..40, again from 50.
    r.w.cameraFrames = [](double now) {
        if(now < 18) return 0L;
        if(now < 40) return static_cast<long>((now - 18) * 30) + 1;
        if(now < 50) return 661L;
        return 661L + static_cast<long>((now - 50) * 30) + 1;
    };
    r.commands.script = {{19.5, "status"}, {27, "status"}, {28, "focus 180"}, {29, "status"}, {30, "focus auto"}, {37, "status"},
                         {38, "af-region 1920 1080 960 540"}, {45, "status"}, {58, "status"}, {59, "quit"}};
    CHECK(r.run() == Outcome::Interrupted);
    const auto& a = r.commands.replies;
    const auto has = [](const std::string& reply, const char* what) { return reply.find(what) != std::string::npos; };
    CHECK(has(a[0], "focus=sweep") || has(a[0], "focus=refine"));  // searching within two seconds of the stream
    CHECK(has(a[1], "focus=locked") && has(a[1], "lens=13"));
    CHECK(a[2] == "ok" && has(a[3], "focus=manual") && has(a[3], "lens=180"));
    CHECK(a[4] == "ok" && has(a[5], "focus=locked") && has(a[5], "lens=13"));
    CHECK(a[6] == "ok");
    CHECK(r.w.windows.back() == "0.50 0.50 0.75 0.75");
    CHECK(has(a[7], "streaming=0") && has(a[7], "focus=idle"));
    CHECK(has(a[8], "focus=locked") && has(a[8], "lens=13"));
    // The firmware is never asked to focus by itself.
    for(const auto& line : r.w.applied) CHECK(line != "focus auto");
    // Each finished search is on the record.
    int searches = 0;
    for(const auto& e : r.w.events) searches += e.kind == "focus";
    CHECK(searches >= 2);  // the first sweep and the one "focus auto" asked for
}

// A host that died while nothing streamed leaves the firmware running in RAM
// with nobody attached. It never goes back to flash by itself.
void testServiceReclaimsAnOrphanedSession() {
    {
        ServiceRig r;  // without reclaim: wait, never touch it, give up
        r.w.personality = Personality::RamOpal;
        CHECK(r.run() == Outcome::Refused);
        CHECK(r.w.resets == 0);
    }
    {
        ServiceRig r;
        r.reclaim = true;
        r.w.personality = Personality::RamOpal;
        r.commands.script = {{2, "status"}, {30, "status"}, {31, "quit"}};
        CHECK(r.run() == Outcome::Interrupted);
        CHECK(r.w.resets == 1);  // once, and not before it has been seen to stay
        CHECK(r.commands.replies[0] == "ok waiting");
        CHECK(r.commands.replies[1].rfind("ok ready", 0) == 0);
        bool recorded = false;
        for(const auto& e : r.w.events) recorded |= e.kind == "reclaim";
        CHECK(recorded);
    }
    {
        ServiceRig r;  // a camera that ignores the reset is not reset again and again
        r.reclaim = true;
        r.w.personality = Personality::RamOpal;
        r.w.resetWorks = false;
        CHECK(r.run() == Outcome::Refused);
        CHECK(r.w.resets == 1);
    }
}

// A stream stop leaves a few sensor-link errors behind and then silence. A
// link that stays dead keeps reporting, about 15 times a second.
void testSensorLinkWatch() {
    CHECK(core::countSensorLinkErrors("PRINT:LeonMss: MIPI timeout\nW: Isp cfg mising: 0\nMIPI timeout") == 2);
    CHECK(core::countSensorLinkErrors("MIPI HS error on ctrl 4, err 0x410000") == 1);
    CHECK(core::countSensorLinkErrors("MIPI Start /dev/mipi4 lanes 4") == 0);
    {
        core::SensorLinkWatch w;  // healthy: a burst of 19 at the stop, then nothing
        long errors = 0;
        bool broken = false;
        for(double t = 0; t < 60; t += 0.2) {
            if(t < 1.0) errors += 4;
            broken |= w.feed(t, errors, false);
        }
        CHECK(!broken);
    }
    {
        core::SensorLinkWatch w;  // while streaming, errors are the stream's business
        long errors = 0;
        bool broken = false;
        for(double t = 0; t < 30; t += 0.2) broken |= w.feed(t, errors += 3, true);
        CHECK(!broken);
    }
    {
        core::SensorLinkWatch w;  // the flood: caught within a few seconds of going idle
        long errors = 0;
        double caught = -1;
        for(double t = 0; t < 30 && caught < 0; t += 0.2) {
            if(w.feed(t, errors += 3, false)) caught = t;
        }
        CHECK(caught > 0 && caught <= 6.5);
    }
}

void testServiceEndsASessionWithADeadSensorLink() {
    ServiceRig r;
    // Streams 18..25, stops, and from 40 on the firmware floods.
    r.w.cameraFrames = [](double now) { return now < 18 ? 0L : now < 25 ? static_cast<long>((now - 18) * 30) + 1 : 211L; };
    struct Flooding : FakeClock {
        using FakeClock::FakeClock;
        ports::CameraPort::LogSink* sink = nullptr;
        void sleep(double s) override {
            w.now += s;
            if(w.now >= 40 && sink && *sink) (*sink)("PRINT:LeonMss: MIPI timeout\nW: Isp cfg mising: 0\nMIPI timeout\nMIPI timeout");
        }
    } clock(r.w);
    clock.sink = &r.cam.sink;
    r.commands.script = {{30, "status"}};
    app::Service service(r.cam, r.bus, r.commands, r.rec, clock);
    app::ServiceConfig cfg;
    cfg.flashDwell = 3;
    cfg.graph.autofocus = core::Autofocus::Builtin;
    CHECK(service.run(cfg) == Outcome::SensorLinkLost);
    CHECK(r.w.now < 50);                                   // within seconds of the flood starting
    CHECK(r.commands.replies[0].rfind("ok ready", 0) == 0);  // and not before
}

void testServiceRetriesAFailedBoot() {
    ServiceRig r;
    r.w.bootFailures = 2;
    r.commands.script = {{60, "status"}, {61, "quit"}};
    CHECK(r.run() == Outcome::Interrupted);
    CHECK(r.commands.replies[0].rfind("ok ready", 0) == 0);
}

void testServiceGivesUpAfterRepeatedBootFailures() {
    ServiceRig r;
    r.w.bootThrows = true;
    CHECK(r.run() == Outcome::BootFailed);
}

void testServiceEndsWhenTheCameraLeaves() {
    ServiceRig r;
    r.w.script = [](World&, double) {};
    struct Dropping : FakeClock {
        using FakeClock::FakeClock;
        void sleep(double s) override {
            w.now += s;
            if(w.now >= 30 && w.personality == Personality::RamOpal) w.personality = Personality::Bootloader;
        }
    } clock(r.w);
    app::Service service(r.cam, r.bus, r.commands, r.rec, clock);
    CHECK(service.run(app::ServiceConfig{}) == Outcome::DeviceLost);
}

void testServiceWaitsForAnotherHostToLetGo() {
    ServiceRig r;
    r.w.personality = Personality::RamStock;  // decomposer's Studio session
    struct Releasing : FakeClock {
        using FakeClock::FakeClock;
        void sleep(double s) override {
            w.now += s;
            if(w.now >= 10 && w.personality == Personality::RamStock) w.personality = Personality::Flash;
        }
    } clock(r.w);
    r.commands.script = {{40, "status"}, {41, "quit"}};
    app::Service service(r.cam, r.bus, r.commands, r.rec, clock);
    CHECK(service.run(app::ServiceConfig{}) == Outcome::Interrupted);
    CHECK(r.commands.replies[0].rfind("ok ready", 0) == 0);

    ServiceRig stuck;
    stuck.w.personality = Personality::RamStock;  // never released
    CHECK(stuck.run() == Outcome::Refused);
}

void testInterrupted() {
    World w;
    w.script = [](World& w, double t) {
        if(t >= 2) w.stop = true;
    };
    CHECK(runWorld(w, 60).outcome == Outcome::Interrupted);
}

void testAwaitFlash() {
    World w;
    FakeCamera cam(w);
    FakeBus bus(w);
    FakeVideo video(w);
    FakeRecorder rec(w);
    FakeClock clock(w);
    app::SessionRunner runner(cam, bus, video, rec, clock);
    w.personality = Personality::Bootloader;
    CHECK(!runner.awaitFlash(10));  // bootloader loop: never returns
    w.personality = Personality::Flash;
    CHECK(runner.awaitFlash(10));
}


// --- the package on the camera's flash ------------------------------------
// Built here byte by byte, the way knowledge base 02 describes it, so that
// no part of a real camera's flash is needed to test the reader.

void put32(core::Bytes& b, std::uint32_t v) {
    for(int i = 0; i < 4; i++) b.push_back(static_cast<std::uint8_t>(v >> (8 * i)));
}

// libnop, as far as the asset index goes: small numbers are one byte, larger
// ones a width prefix and little-endian bytes.
void putInt(core::Bytes& b, std::uint64_t v) {
    if(v < 0x80) {
        b.push_back(static_cast<std::uint8_t>(v));
    } else if(v <= 0xffff) {
        b.push_back(0x81);
        b.push_back(static_cast<std::uint8_t>(v));
        b.push_back(static_cast<std::uint8_t>(v >> 8));
    } else {
        b.push_back(0x82);
        put32(b, static_cast<std::uint32_t>(v));
    }
}

struct FakeAsset {
    std::string key;
    std::uint64_t offset, size;
};

core::Bytes assetIndex(const std::vector<FakeAsset>& assets) {
    core::Bytes b = {0xb9, 0x01, 0xbb};
    putInt(b, assets.size());
    for(const auto& a : assets) {
        b.push_back(0xbd);
        putInt(b, a.key.size());
        b.insert(b.end(), a.key.begin(), a.key.end());
        b.push_back(0xb9);
        b.push_back(0x03);
        putInt(b, a.offset);
        putInt(b, a.size);
        putInt(b, 64);
    }
    return b;
}

struct FakeSection {
    std::string name;
    core::Bytes data;
};

core::Bytes flashWith(const std::vector<FakeSection>& sections) {
    core::Bytes flash(core::kFlashPackageOffset, 0xff);
    flash.push_back('B');
    flash.push_back('R');
    std::uint32_t offset = 0x200;
    core::Bytes body;
    for(const auto& s : sections) {
        std::string name = s.name;
        name.resize(16, '\0');
        flash.insert(flash.end(), name.begin(), name.end());
        put32(flash, static_cast<std::uint32_t>(s.data.size()));
        put32(flash, offset + static_cast<std::uint32_t>(body.size()));
        put32(flash, core::djb2(s.data.data(), s.data.size()));
        flash.push_back(0x00);
        flash.push_back(0x07);
        body.insert(body.end(), s.data.begin(), s.data.end());
    }
    flash.resize(core::kFlashPackageOffset + 0x200, 0x00);
    flash.insert(flash.end(), body.begin(), body.end());
    flash.resize(flash.size() + 4096, 0xff);
    return flash;
}

// Stands in for zlib: the "compressed" firmware is its bytes reversed.
core::Bytes reversed(const std::uint8_t* data, std::size_t size) {
    return core::Bytes(std::reverse_iterator<const std::uint8_t*>(data + size), std::reverse_iterator<const std::uint8_t*>(data));
}

core::Bytes patterned(std::size_t n, std::uint8_t seed) {
    core::Bytes b(n);
    for(std::size_t i = 0; i < n; i++) b[i] = static_cast<std::uint8_t>(seed + i * 7);
    return b;
}

std::string thrownBy(const std::function<void()>& f) {
    try {
        f();
    } catch(const std::exception& e) {
        return e.what();
    }
    return "";
}

std::vector<FakeSection> shippedLayout() {
    // Tuning first, then the network, then the script, as on the camera;
    // the network is larger than 64 KiB so that a four-byte number is read.
    core::Bytes storage = patterned(300, 1);
    const core::Bytes network = patterned(70000, 2), script = patterned(50, 3);
    storage.resize(320, 0);
    storage.insert(storage.end(), network.begin(), network.end());
    storage.insert(storage.end(), script.begin(), script.end());
    const auto index = assetIndex({{"/node/3/__script", 70320, 50}, {"/node/5/__blob", 320, 70000}, {"/pipeline/camTuning", 0, 300}});
    return {{"__firmware", patterned(5000, 9)}, {"pipeline", patterned(40, 4)}, {"assets", index}, {"asset_storage", storage}};
}

void testFlashChecksum() {
    const std::string s = "a";
    CHECK(core::djb2(nullptr, 0) == 5381);
    CHECK(core::djb2(reinterpret_cast<const std::uint8_t*>(s.data()), 1) == 5381u * 33 + 'a');
}

void testExtractsTheThreeFilesFromAFlashDump() {
    const auto flash = flashWith(shippedLayout());
    const auto x = core::extractFromFlash(flash, reversed);
    CHECK(x.sections.size() == 4);
    CHECK(x.sections[0].name == "__firmware" && x.sections[0].size == 5000 && x.sections[0].type == 0x0700);
    CHECK(x.files.size() == 3);
    const auto packed = patterned(5000, 9);
    CHECK(x.files[0].name == "firmware.mvcmd" && x.files[0].data == reversed(packed.data(), packed.size()));
    CHECK(x.files[1].name == "camTuning.bin" && x.files[1].data == patterned(300, 1));
    CHECK(x.files[2].name == "detection.blob" && x.files[2].data == patterned(70000, 2));
    CHECK(!x.knownPackage);  // not the camera's own package
}

void testTheNetworkIsFoundWhateverItsNodeNumber() {
    auto layout = shippedLayout();
    layout[2].data = assetIndex({{"/node/9/__blob", 320, 70000}, {"/pipeline/camTuning", 0, 300}});
    const auto x = core::extractFromFlash(flashWith(layout), reversed);
    CHECK(x.files[2].data == patterned(70000, 2));
}

void testAFileThatIsNotAFlashDumpIsRefusedInWords() {
    CHECK(thrownBy([] { core::extractFromFlash(core::Bytes(100, 0), reversed); }).find("too short") != std::string::npos);
    CHECK(thrownBy([] { core::extractFromFlash(core::Bytes(core::kFlashPackageOffset + 4096, 0xff), reversed); }).find("no firmware package") !=
          std::string::npos);
}

void testADamagedDumpIsRefused() {
    auto flash = flashWith(shippedLayout());
    flash[core::kFlashPackageOffset + 0x200 + 100] ^= 0x01;  // one bit, inside __firmware
    const auto why = thrownBy([&] { core::extractFromFlash(flash, reversed); });
    CHECK(why.find("__firmware") != std::string::npos && why.find("damaged") != std::string::npos);

    auto cut = flashWith(shippedLayout());
    cut.resize(core::kFlashPackageOffset + 0x200 + 6000);  // ends inside the package
    CHECK(thrownBy([&] { core::extractFromFlash(cut, reversed); }).find("incomplete") != std::string::npos);
}

void testAnAssetOutsideTheStorageIsRefused() {
    auto layout = shippedLayout();
    layout[2].data = assetIndex({{"/node/5/__blob", 320, 70000}, {"/pipeline/camTuning", 70000, 9000}});
    CHECK(thrownBy([&] { core::extractFromFlash(flashWith(layout), reversed); }).find("outside") != std::string::npos);

    layout[2].data = assetIndex({{"/pipeline/camTuning", 0, 300}});
    CHECK(thrownBy([&] { core::extractFromFlash(flashWith(layout), reversed); }).find("no detection network") != std::string::npos);

    layout[2].data = {0xb9, 0x01, 0xbb, 0x02, 0xbd, 0x40, 'x'};  // a string longer than the index
    CHECK(thrownBy([&] { core::extractFromFlash(flashWith(layout), reversed); }).find("ends early") != std::string::npos);
}

}  // namespace

int main() {
    testClassification();
    testJson();
    testControlParsing();
    testCleanSession();
    testACameraThatHasJustArrivedIsRestedBeforeTheBoot();
    testRefusesWhenAnotherHostHoldsTheCamera();
    testBootFailure();
    testNoVideoNode();
    testSensorNeverProduces();
    testDiesYoung();
    testSilentStall();
    testHostLinkLost();
    testSharpnessSpread();
    testObserveFlash();
    testVideoWaitsForTheFirmwareToSettle();
    testServiceBootsSettlesAndTakesCommands();
    testServiceHoldsSettingsUntilTheStreamRuns();
    testAClientDrainsTheVideoSenderBeforeClosing();
    testADrainThatIsNeverResumedExpires();
    testFocusSweepFindsThePeakAndHolds();
    testFocusFollowsASubjectThatMoved();
    testFocusWithAMovingSubject();
    testFocusSweepsAgainWhenSmallStepsCannotFindTheWayBack();
    testFocusDoesNotSearchInTheDark();
    testFocusResumesFromTheHeldPosition();
    testServiceFocusesByItself();
    testServiceReclaimsAnOrphanedSession();
    testServiceBootsARestingCameraAtOnceAndAFreshOneLater();
    testSensorLinkWatch();
    testServiceEndsASessionWithADeadSensorLink();
    testServiceRetriesAFailedBoot();
    testServiceGivesUpAfterRepeatedBootFailures();
    testServiceEndsWhenTheCameraLeaves();
    testServiceWaitsForAnotherHostToLetGo();
    testInterrupted();
    testAwaitFlash();
    testFlashChecksum();
    testExtractsTheThreeFilesFromAFlashDump();
    testTheNetworkIsFoundWhateverItsNodeNumber();
    testAFileThatIsNotAFlashDumpIsRefusedInWords();
    testADamagedDumpIsRefused();
    testAnAssetOutsideTheStorageIsRefused();
    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
