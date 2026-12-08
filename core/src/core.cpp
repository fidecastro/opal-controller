#include <cstdio>

#include <sstream>

#include "opalctl/core/control.hpp"
#include "opalctl/core/event.hpp"
#include "opalctl/core/model.hpp"
#include "opalctl/core/session.hpp"

namespace opalctl::core {

Personality classify(unsigned productId, unsigned bcdDevice) {
    switch(productId) {
        case 0x2485: return Personality::Rom;
        case 0xF63C: return Personality::Bootloader;
        case 0xF63D: return Personality::Flash;
        case 0xF63B: return bcdDevice == 0x0410 ? Personality::RamOpal : Personality::RamStock;
        default: return Personality::Absent;
    }
}

const char* name(Personality p) {
    switch(p) {
        case Personality::Absent: return "absent";
        case Personality::Rom: return "rom";
        case Personality::Bootloader: return "bootloader";
        case Personality::Flash: return "flash";
        case Personality::RamStock: return "ram-stock";
        case Personality::RamOpal: return "ram-opal";
    }
    return "?";
}

std::map<std::string, std::string> describe(const GraphSpec& g) {
    auto b = [](bool v) { return std::string(v ? "1" : "0"); };
    return {
        {"usb2", b(g.usb2)},
        {"control", b(g.control)},
        {"autofocus", name(g.autofocus)},
        {"firmware_log", g.firmwareLog},
        {"watchdog_ms", std::to_string(g.watchdogMs)},
        {"preview_metadata_only", b(g.previewMetadataOnly)},
        {"microphone_nodes", b(g.microphoneNodes)},
        {"microphone_variant", std::to_string(g.microphoneVariant)},
        {"hold_sensor_power", b(g.holdSensorPower)},
        {"detection_network", b(!g.detectionBlobPath.empty())},
    };
}

const char* name(Outcome o) {
    switch(o) {
        case Outcome::Clean: return "clean";
        case Outcome::Interrupted: return "interrupted";
        case Outcome::Refused: return "refused";
        case Outcome::BootFailed: return "boot_failed";
        case Outcome::NoVideoNode: return "no_video_node";
        case Outcome::NoFrames: return "no_frames";
        case Outcome::Stalled: return "stalled";
        case Outcome::DeviceLost: return "device_lost";
        case Outcome::HostLinkLost: return "host_link_lost";
        case Outcome::SensorLinkLost: return "sensor_link_lost";
    }
    return "?";
}

LogMark classifyLog(const std::string& line) {
    auto has = [&](const char* s) { return line.find(s) != std::string::npos; };
    if(has("MIPI timeout")) return LogMark::MipiTimeout;
    if(has("MIPI DPHY") && has("error")) return LogMark::MipiError;
    if(has("MIPI Start")) return LogMark::MipiStart;
    if(has("Fatal") || has("fatal error")) return LogMark::Fatal;
    if(has("ENABLE WATCHDOG")) return LogMark::Watchdog;
    return LogMark::None;
}

const char* name(LogMark m) {
    switch(m) {
        case LogMark::None: return "none";
        case LogMark::MipiStart: return "mipi_start";
        case LogMark::MipiTimeout: return "mipi_timeout";
        case LogMark::MipiError: return "mipi_error";
        case LogMark::Fatal: return "fatal";
        case LogMark::Watchdog: return "watchdog";
    }
    return "?";
}

SessionMonitor::SessionMonitor(MonitorConfig cfg, double startTime) : cfg_(cfg), start_(startTime), lastProgress_(startTime) {}

std::optional<Outcome> SessionMonitor::feed(const Sample& s) {
    // Order matters: a camera that left the bus also kills the link, and the
    // bus is the more specific fact.
    if(s.personality != cfg_.expected) return Outcome::DeviceLost;
    if(!s.linkAlive) return Outcome::HostLinkLost;

    if(s.videoFrames > lastFrames_) {
        if(firstFrameAt_ < 0) firstFrameAt_ = s.t;
        lastFrames_ = s.videoFrames;
        lastProgress_ = s.t;
        return std::nullopt;
    }
    if(firstFrameAt_ < 0) {
        if(s.t - start_ >= cfg_.firstFrameDeadline) return Outcome::NoFrames;
        return std::nullopt;
    }
    if(s.t - lastProgress_ >= cfg_.stallSeconds) return Outcome::Stalled;
    return std::nullopt;
}

double relativeSpread(const double* values, int count) {
    if(count < 2) return 0;
    double sum = 0;
    for(int i = 0; i < count; i++) sum += values[i];
    const double mean = sum / count;
    if(mean <= 0) return 0;
    double sq = 0;
    for(int i = 0; i < count; i++) sq += (values[i] - mean) * (values[i] - mean);
    double var = sq / count, root = var;
    // Newton's method: core/ takes no dependency beyond <cstdio>.
    if(root > 0) for(int i = 0; i < 40; i++) root = 0.5 * (root + var / root);
    return root / mean;
}

int countSensorLinkErrors(const std::string& text) {
    int n = 0;
    for(const char* needle : {"MIPI timeout", "MIPI HS error"}) {
        for(auto at = text.find(needle); at != std::string::npos; at = text.find(needle, at + 1)) n++;
    }
    return n;
}

bool SensorLinkWatch::feed(double t, long errors, bool streaming) {
    if(streaming) {
        idleSince_ = windowAt_ = -1;
        return false;
    }
    if(idleSince_ < 0) idleSince_ = t;
    if(t - idleSince_ < kGraceSeconds) return false;
    if(windowAt_ < 0) {
        windowAt_ = t;
        windowCount_ = errors;
        return false;
    }
    if(t - windowAt_ < kWindowSeconds) return false;
    const bool broken = errors - windowCount_ >= kErrorsPerWindow;
    windowAt_ = t;
    windowCount_ = errors;
    return broken;
}

const char* name(Autofocus a) {
    switch(a) {
        case Autofocus::Host: return "host";
        case Autofocus::Builtin: return "builtin";
        case Autofocus::Pdaf: return "pdaf";
        case Autofocus::Off: return "off";
    }
    return "?";
}

const std::vector<std::string>& effectNames() {
    static const std::vector<std::string> names{"off", "mono", "negative", "solarize", "sepia", "posterize", "whiteboard", "blackboard", "aqua"};
    return names;
}

const std::vector<std::string>& sceneNames() {
    static const std::vector<std::string> names{"off",    "face_priority", "action", "portrait", "landscape",   "night",
                                                "night_portrait", "theatre", "beach",    "snow",        "sunset",
                                                "steadyphoto",    "fireworks", "sports", "party",       "candlelight", "barcode"};
    return names;
}

namespace {
bool wholeNumber(const std::string& s, int& out) {
    if(s.empty() || s.size() > 6) return false;
    int v = 0;
    for(char ch : s) {
        if(ch < '0' || ch > '9') return false;
        v = v * 10 + (ch - '0');
    }
    out = v;
    return true;
}
bool known(const std::vector<std::string>& names, const std::string& n) {
    for(const auto& x : names) {
        if(x == n) return true;
    }
    return false;
}
}  // namespace

ParsedControl parseControl(const std::string& line) {
    std::istringstream in(line);
    std::string verb;
    std::vector<std::string> args;
    in >> verb;
    for(std::string a; in >> a;) args.push_back(a);

    auto fail = [](const std::string& why) { return ParsedControl{std::nullopt, why}; };
    auto ok = [](ControlRequest r) { return ParsedControl{r, ""}; };
    ControlRequest r;

    if(verb == "autofocus") {
        if(!args.empty()) return fail("autofocus takes no argument");
        r.kind = ControlKind::AutoFocus;
        return ok(r);
    }
    if(verb == "focus" || verb == "wb") {
        const bool focus = verb == "focus";
        if(args.size() != 1) return fail(verb + (focus ? " takes 0..255 or auto" : " takes 1000..12000 or auto"));
        if(args[0] == "auto") {
            r.kind = focus ? ControlKind::AutoFocus : ControlKind::AutoWhiteBalance;
            return ok(r);
        }
        const int lo = focus ? 0 : 1000, hi = focus ? 255 : 12000;
        if(!wholeNumber(args[0], r.a) || r.a < lo || r.a > hi) return fail(verb + (focus ? " takes 0..255 or auto" : " takes 1000..12000 or auto"));
        r.kind = focus ? ControlKind::ManualFocus : ControlKind::ManualWhiteBalance;
        return ok(r);
    }
    if(verb == "effect" || verb == "scene") {
        const bool effect = verb == "effect";
        if(args.size() != 1 || !known(effect ? effectNames() : sceneNames(), args[0])) return fail("unknown " + verb);
        r.kind = effect ? ControlKind::Effect : ControlKind::Scene;
        r.name = args[0];
        return ok(r);
    }
    if(verb == "af-region" || verb == "ae-region") {
        int v[4];
        if(args.size() != 4) return fail(verb + " takes X Y WIDTH HEIGHT");
        for(int i = 0; i < 4; i++) {
            if(!wholeNumber(args[i], v[i]) || v[i] > 65535) return fail(verb + " takes X Y WIDTH HEIGHT");
        }
        if(v[2] == 0 || v[3] == 0) return fail(verb + " needs a non-empty region");
        r.kind = verb == "af-region" ? ControlKind::FocusRegion : ControlKind::ExposureRegion;
        r.a = v[0], r.b = v[1], r.c = v[2], r.d = v[3];
        return ok(r);
    }
    return ParsedControl{};  // not a control verb
}

std::string settingGroup(const ControlRequest& r) {
    switch(r.kind) {
        case ControlKind::ManualFocus:
        case ControlKind::AutoFocus: return "focus";
        case ControlKind::ManualWhiteBalance:
        case ControlKind::AutoWhiteBalance: return "wb";
        case ControlKind::Effect: return "effect";
        case ControlKind::Scene: return "scene";
        case ControlKind::ExposureRegion: return "ae-region";
        case ControlKind::FocusRegion: return "";
    }
    return "";
}

std::string describe(const ControlRequest& r) {
    const auto n = [](int v) { return std::to_string(v); };
    switch(r.kind) {
        case ControlKind::ManualFocus: return "focus " + n(r.a);
        case ControlKind::AutoFocus: return "focus auto";
        case ControlKind::ManualWhiteBalance: return "wb " + n(r.a);
        case ControlKind::AutoWhiteBalance: return "wb auto";
        case ControlKind::Effect: return "effect " + r.name;
        case ControlKind::Scene: return "scene " + r.name;
        case ControlKind::FocusRegion: return "af-region " + n(r.a) + " " + n(r.b) + " " + n(r.c) + " " + n(r.d);
        case ControlKind::ExposureRegion: return "ae-region " + n(r.a) + " " + n(r.b) + " " + n(r.c) + " " + n(r.d);
    }
    return "?";
}

static std::string escape(const std::string& in) {
    std::string out;
    out.reserve(in.size() + 2);
    for(unsigned char c : in) {
        switch(c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if(c < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof buf, "\\u%04x", c);
                    out += buf;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    return out;
}

std::string toJsonLine(const Event& e) {
    char t[32];
    std::snprintf(t, sizeof t, "%.3f", e.wallTime);
    std::string out = std::string("{\"t\":") + t + ",\"kind\":\"" + escape(e.kind) + "\"";
    for(const auto& [k, v] : e.fields) out += ",\"" + escape(k) + "\":\"" + escape(v) + "\"";
    out += "}";
    return out;
}

}  // namespace opalctl::core
