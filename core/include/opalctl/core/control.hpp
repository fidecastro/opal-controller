#pragma once
// Camera controls a client may ask for, and the text form they arrive in.
// Parsing and validation are domain rules and live here; turning a request
// into the host library's message is the camera adapter's job.

#include <optional>
#include <string>
#include <vector>

namespace opalctl::core {

enum class ControlKind {
    ManualFocus,         // a = lens position 0..255
    AutoFocus,           // continuous autofocus
    ManualWhiteBalance,  // a = colour temperature in kelvin, 1000..12000
    AutoWhiteBalance,
    Effect,              // name: one of effectNames()
    Scene,               // name: one of sceneNames()
    FocusRegion,         // a,b,c,d = x,y,width,height in sensor pixels
    ExposureRegion,      // same
};

struct ControlRequest {
    ControlKind kind = ControlKind::AutoFocus;
    int a = 0, b = 0, c = 0, d = 0;
    std::string name;
};

// What the camera reports about itself, read from the metadata of its most
// recent frame. -1 where nothing has been reported yet.
struct Telemetry {
    long frames = 0;
    int lensPosition = -1;
    int exposureUs = -1;
    int iso = -1;
    // Measured by the host on the preview picture, inside the focus window;
    // -1 when the preview carries no pixels.
    double sharpness = -1;
    double luma = -1;
};

// "off" first in both lists; the order is otherwise the firmware's enum order.
const std::vector<std::string>& effectNames();
const std::vector<std::string>& sceneNames();

struct ParsedControl {
    std::optional<ControlRequest> request;  // empty: not a control verb, or invalid
    std::string error;                      // set when the verb was ours but the arguments were wrong
};

// Lines: "focus N" | "focus auto" | "autofocus" | "wb K" | "wb auto" |
// "effect NAME" | "scene NAME" | "af-region X Y W H" | "ae-region X Y W H".
ParsedControl parseControl(const std::string& line);

// Controls come in groups where the latest request replaces the earlier one
// ("focus 140" and "focus auto" are the same setting). Returns the group's
// name, or an empty string for a one-off action that is not a setting
// (af-region: aim autofocus once at a spot).
std::string settingGroup(const ControlRequest& r);

// The canonical text of a request, for the record.
std::string describe(const ControlRequest& r);

}  // namespace opalctl::core
