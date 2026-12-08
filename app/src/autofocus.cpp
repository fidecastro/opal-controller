#include "opalctl/app/autofocus.hpp"

#include <cstdio>
#include <exception>

namespace opalctl::app {

void Autofocus::focusCentre() {
    // The middle half of the frame, where a webcam's subject is.
    camera_.setFocusWindow(0.25, 0.25, 0.75, 0.75);
    search_.sweep();
}

void Autofocus::focusArea(double x0, double y0, double x1, double y1) {
    camera_.setFocusWindow(x0, y0, x1, y1);
    search_.sweep();
}

void Autofocus::resume() {
    search_.resume();
}

void Autofocus::pause() {
    search_.off();
}

void Autofocus::tick(double now) {
    if(!active()) return;
    const auto t = camera_.telemetry();
    if(t.sharpness < 0) return;  // no picture measured yet
    const auto lens = search_.feed(core::FocusSample{now, t.frames, t.sharpness, t.luma});
    if(lens) {
        try {
            core::ControlRequest move;
            move.kind = core::ControlKind::ManualFocus;
            move.a = *lens;
            camera_.apply(move);
        } catch(const std::exception& e) {
            emit_("command_failed", {{"control", "focus " + std::to_string(*lens)}, {"detail", e.what()}});
        }
    }
    // Probes that leave the lens where it was are not news.
    if(const auto r = search_.takeResult(); r && (r->moved || std::string(r->kind) == "sweep")) {
        char sharp[32];
        std::snprintf(sharp, sizeof sharp, "%.2f", r->sharpness);
        emit_("focus", {{"search", r->kind}, {"lens", std::to_string(r->position)}, {"sharpness", sharp}, {"positions_tried", std::to_string(r->positionsTried)}});
    }
}

}  // namespace opalctl::app
