// opalctl: composition root. Wires adapters into the application layer.
//
//   opalctl status
//   opalctl reset
//   opalctl session --fw FILE --tuning FILE [options]
//   opalctl soak    --fw FILE --tuning FILE --boots N [options]
//   opalctl graph   [graph options]     print the graph that would be sent
//   opalctl observe [--seconds N]       measure the camera on its flash firmware
//   opalctl serve   --fw FILE --tuning FILE [--socket PATH] [graph options]
//                                       hold a hybrid session for a client

#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <map>
#include <string>

#include "opalctl/adapters/adapters.hpp"
#include "opalctl/app/service.hpp"
#include "opalctl/app/session_runner.hpp"

using namespace opalctl;

namespace {

void usage() {
    std::cout << "usage: opalctl version | status | reset | extract ... | session ... | soak ... | graph ... | observe ... | serve ...\n"
                 "  extract FLASH_DUMP [--out DIR] [--force]\n"
                 "                         take firmware.mvcmd, camTuning.bin and detection.blob out of a\n"
                 "                         dump of your camera's flash (default DIR:\n"
                 "                         ~/.local/share/opal-controller, or under XDG_DATA_HOME). Works on\n"
                 "                         the file only; no camera needed.\n"
                 "  session/soak/serve options:\n"
                 "    --fw FILE            firmware image to RAM-boot (required)\n"
                 "    --tuning FILE        camera tuning blob (required)\n"
                 "    --seconds N          healthy session length (default 60)\n"
                 "    --boots N            soak only: number of sessions (default 10)\n"
                 "    --video-delay N      wait N seconds after boot before opening the video\n"
                 "    --record FILE        event log (default: state dir, one file per run)\n"
                 "    --label TEXT         free text stored with the run\n"
                 "    --autofocus host|builtin|pdaf|off   who focuses (default host)\n"
                 "    --reclaim              serve: reset a camera left running the RAM firmware\n"
                 "                           by a host that is gone (only if no other controller runs)\n"
                 "    --socket PATH          serve: where to listen (default: opal-controller.sock in\n"
                 "                           XDG_RUNTIME_DIR)\n"
                 "    --mic-nodes            include the microphone; without it the mic is silent\n"
                 "    --firmware-log debug|warn|off   how much of its console the firmware sends\n"
                 "    --watchdog-ms N        firmware resets itself after N ms without the host (default 0: off)\n"
                 "    --no-control --no-preview --preview-pixels --hold-sensor-power --usb2\n"
                 "    --detection-blob FILE  the shipped detection network; without it a stopped\n"
                 "                           stream does not reliably start again\n"
                 "                         graph variants, one experimental variable each\n";
}

std::string defaultDataDir() {
    const char* data = std::getenv("XDG_DATA_HOME");
    std::filesystem::path base = data && *data ? data : std::string(std::getenv("HOME") ? std::getenv("HOME") : ".") + "/.local/share";
    return (base / "opal-controller").string();
}

// The camera's three files, out of a dump of its flash. Offline.
int extract(int argc, char** argv) {
    std::string dump, out = defaultDataDir();
    bool force = false;
    for(int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        if(a == "--force") force = true;
        else if(a == "--out" && i + 1 < argc) out = argv[++i];
        else if(!a.empty() && a[0] != '-' && dump.empty()) dump = a;
        else {
            std::cerr << "extract: unexpected argument " << a << "\n";
            return 2;
        }
    }
    if(dump.empty()) {
        std::cerr << "extract: give the flash dump to read\n";
        return 2;
    }
    try {
        const core::Extraction x = core::extractFromFlash(adapters::readWholeFile(dump), adapters::inflateZlib);
        // Nothing is written unless everything can be.
        if(!force) {
            for(const auto& f : x.files) {
                const auto path = std::filesystem::path(out) / f.name;
                if(std::filesystem::exists(path)) {
                    std::cerr << path.string() << " already exists; nothing written (give --force to replace)\n";
                    return 1;
                }
            }
        }
        for(const auto& s : x.sections) std::cout << "section " << s.name << "  " << s.size << " bytes  checksum ok\n";
        for(const auto& f : x.files) {
            const auto path = (std::filesystem::path(out) / f.name).string();
            adapters::writeNewFile(path, f.data, force);
            std::cout << "wrote " << path << "  " << f.data.size() << " bytes\n";
        }
        if(x.knownPackage) {
            std::cout << "This is the firmware package opal-controller was developed and measured with.\n";
        } else {
            std::cout << "NOTE: this package differs from the one opal-controller was developed with\n"
                         "(a different firmware version). The files are intact, but nothing here has\n"
                         "been measured against them. See docs/GETTING-THE-FIRMWARE.md.\n";
        }
        return 0;
    } catch(const std::exception& e) {
        std::cerr << "extract: " << e.what() << "\n";
        return 1;
    }
}

std::string defaultRecordPath() {
    const char* state = std::getenv("XDG_STATE_HOME");
    std::filesystem::path base = state && *state ? state : std::string(std::getenv("HOME") ? std::getenv("HOME") : ".") + "/.local/state";
    char stamp[32];
    const std::time_t now = std::time(nullptr);
    std::strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", std::localtime(&now));
    return (base / "opal-controller" / "runs" / (std::string(stamp) + ".jsonl")).string();
}

}  // namespace

int main(int argc, char** argv) {
    if(argc < 2) {
        usage();
        return 2;
    }
    const std::string cmd = argv[1];
    if(cmd == "version" || cmd == "--version") {
        // One line, for people and for decomposer's setup, which uses it to
        // tell whether the installed controller is the release it needs.
        std::cout << "opalctl " OPALCTL_VERSION "\n";
        return 0;
    }
    if(cmd == "extract") return extract(argc, argv);
    adapters::SysfsBus bus;

    if(cmd == "status") {
        const auto s = bus.probe();
        std::cout << core::name(s.personality);
        if(s.personality != core::Personality::Absent) std::cout << "  port " << s.port << "  " << s.speedMbps << " Mbps";
        std::cout << "\n";
        return 0;
    }
    if(cmd == "reset") {
        if(!bus.resetToBootloader()) {
            std::cerr << "no camera in a switchable state\n";
            return 1;
        }
        std::cout << "mode switch sent\n";
        return 0;
    }
    if(cmd != "session" && cmd != "soak" && cmd != "graph" && cmd != "observe" && cmd != "serve") {
        usage();
        return 2;
    }

    app::SessionConfig cfg;
    int boots = cmd == "soak" ? 10 : 1;
    bool reclaim = false;
    std::string record, label, socketPath;
    for(int i = 2; i < argc; i++) {
        const std::string a = argv[i];
        auto value = [&]() -> std::string {
            if(i + 1 >= argc) {
                std::cerr << "missing value for " << a << "\n";
                std::exit(2);
            }
            return argv[++i];
        };
        if(a == "--fw") cfg.graph.firmwarePath = value();
        else if(a == "--tuning") cfg.graph.tuningPath = value();
        else if(a == "--seconds") cfg.seconds = std::atof(value().c_str());
        else if(a == "--boots") boots = std::atoi(value().c_str());
        else if(a == "--video-delay") cfg.videoOpenDelay = std::atof(value().c_str());
        else if(a == "--record") record = value();
        else if(a == "--label") label = value();
        else if(a == "--no-control") cfg.graph.control = false;
        else if(a == "--reclaim") reclaim = true;
        else if(a == "--no-preview") cfg.graph.preview = false;
        else if(a == "--firmware-log") cfg.graph.firmwareLog = value();
        else if(a == "--watchdog-ms") cfg.graph.watchdogMs = std::stoi(value());
        else if(a == "--autofocus") {
            const std::string v = value();
            if(v == "host") cfg.graph.autofocus = core::Autofocus::Host;
            else if(v == "builtin") cfg.graph.autofocus = core::Autofocus::Builtin;
            else if(v == "pdaf") cfg.graph.autofocus = core::Autofocus::Pdaf;
            else if(v == "off") cfg.graph.autofocus = core::Autofocus::Off;
            else throw std::runtime_error("--autofocus takes host, builtin, pdaf or off");
        }
        else if(a == "--preview-pixels") cfg.graph.previewMetadataOnly = false;
        else if(a == "--mic-nodes") cfg.graph.microphoneNodes = true;
        else if(a == "--mic-variant") cfg.graph.microphoneVariant = std::atoi(value().c_str());
        else if(a == "--hold-sensor-power") cfg.graph.holdSensorPower = true;
        else if(a == "--usb2") cfg.graph.usb2 = true;
        else if(a == "--socket") socketPath = value();
        else if(a == "--detection-blob") cfg.graph.detectionBlobPath = value();
        else {
            std::cerr << "unknown option " << a << "\n";
            usage();
            return 2;
        }
    }
    if(cmd == "graph") {
        // The tuning blob is only read at boot; describing needs no files.
        cfg.graph.tuningPath.clear();
        adapters::DepthaiCamera camera;
        std::cout << camera.describeGraph(cfg.graph);
        return 0;
    }
    const bool observe = cmd == "observe";
    for(const auto& f : {cfg.graph.firmwarePath, cfg.graph.tuningPath}) {
        if(observe) break;
        if(f.empty() || !std::filesystem::exists(f)) {
            std::cerr << "--fw and --tuning must name existing files\n";
            return 2;
        }
    }
    if(record.empty()) record = defaultRecordPath();

    adapters::SystemClock clock;
    adapters::JsonlRecorder recorder(record, cmd != "serve");
    adapters::DepthaiCamera camera;
    adapters::V4l2Video video;
    app::SessionRunner runner(camera, bus, video, recorder, clock);

    recorder.record({clock.wall(), "run_start", {{"command", cmd}, {"boots", std::to_string(boots)}, {"label", label}}});
    std::cerr << "recording to " << record << "\n";

    if(cmd == "serve") {
        if(socketPath.empty()) {
            const char* rt = std::getenv("XDG_RUNTIME_DIR");
            socketPath = std::string(rt && *rt ? rt : "/tmp") + "/opal-controller.sock";
        }
        try {
            adapters::UnixSocketCommands commands(socketPath);
            std::cerr << "serving on " << socketPath << "\n";
            if(cfg.graph.detectionBlobPath.empty()) {
                std::cerr << "warning: no --detection-blob. Without the shipped detection network a video stream\n"
                             "         that has been stopped does not reliably start again; keep the stream open.\n";
            }
            app::ServiceConfig sc;
            sc.reclaim = reclaim;
            sc.graph = cfg.graph;
            sc.settleSeconds = cfg.videoOpenDelay;
            app::Service service(camera, bus, commands, recorder, clock);
            const auto outcome = service.run(sc);
            std::cerr << "service ended: " << core::name(outcome) << "\n";
            return outcome == core::Outcome::Interrupted ? 0 : 4;
        } catch(const std::exception& e) {
            std::cerr << e.what() << "\n";
            return 2;
        }
    }

    std::map<std::string, int> tally;
    int rc = 0;
    for(int n = 1; n <= boots && !clock.stopRequested(); n++) {
        const auto report = observe ? runner.observe(cfg) : runner.run(cfg);
        tally[core::name(report.outcome)]++;
        std::printf("session %d/%d: %s  boot %.1fs  first frame %.1fs  streamed %.0fs  video %ld  preview %ld  luma %.0f  sharpness %.2f spread %.0f%%%s%s\n",
                    n, boots, core::name(report.outcome), report.bootSeconds, report.timeToFirstFrame, report.streamedSeconds, report.videoFrames,
                    report.previewFrames, report.meanLuma, report.meanSharpness, report.sharpnessSpread * 100, report.detail.empty() ? "" : "  ",
                    report.detail.c_str());
        std::fflush(stdout);
        if(report.outcome != core::Outcome::Clean) rc = 1;
        if(report.outcome == core::Outcome::Refused) break;
        if(observe) continue;  // nothing was booted: the camera never left flash

        // Every session ends with the camera rebooting to its flash firmware.
        // If it does not come back, stop: retrying only prolongs a boot loop.
        if(!runner.awaitFlash(cfg.returnToFlashDeadline)) {
            std::cerr << "camera did not return to flash firmware; unplug it for 30-60 s (knowledge base 08)\n";
            recorder.record({clock.wall(), "abort", {{"reason", "no return to flash"}}});
            rc = 3;
            break;
        }
        if(n < boots) clock.sleep(5);
    }

    std::string summary;
    for(const auto& [k, v] : tally) summary += k + "=" + std::to_string(v) + " ";
    std::cout << "tally: " << summary << "\n";
    std::map<std::string, std::string> fields;
    for(const auto& [k, v] : tally) fields[k] = std::to_string(v);
    recorder.record({clock.wall(), "run_end", fields});
    return rc;
}
