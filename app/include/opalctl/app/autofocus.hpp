#pragma once
// Application layer: drives the core's focus search against the camera.
// Reads the camera's own sharpness measurement, feeds the search, sends the
// lens positions it asks for and records each finished search.

#include <functional>
#include <map>
#include <string>

#include "opalctl/core/focus.hpp"
#include "opalctl/ports/ports.hpp"

namespace opalctl::app {

class Autofocus {
   public:
    using Emit = std::function<void(const std::string& kind, std::map<std::string, std::string> fields)>;

    Autofocus(ports::CameraPort& camera, Emit emit, core::FocusConfig cfg = {}) : camera_(camera), emit_(std::move(emit)), search_(cfg) {}

    // Focus on the whole centre of the picture, or on one area of it
    // (fractions of the frame, 0..1). Both start a full search.
    void focusCentre();
    void focusArea(double x0, double y0, double x1, double y1);
    void resume();  // the stream restarted
    void pause();   // the stream stopped, or focus went manual

    void tick(double now);
    // While true the caller should tick once per frame, not at its idle pace.
    bool searching() const { return search_.searching(); }
    bool active() const { return search_.phase() != core::FocusSearch::Phase::Off; }
    const char* state() const { return core::name(search_.phase()); }

    static constexpr double kFastTick = 0.03;

   private:
    ports::CameraPort& camera_;
    Emit emit_;
    core::FocusSearch search_;
};

}  // namespace opalctl::app
