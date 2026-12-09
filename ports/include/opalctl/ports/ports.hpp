#pragma once
// The boundaries of the application. Everything that touches hardware, the
// kernel, the disk or the clock sits behind one of these interfaces; the
// application layer depends on nothing else. Standard library only.

#include <functional>
#include <optional>
#include <string>

#include "opalctl/core/control.hpp"
#include "opalctl/core/event.hpp"
#include "opalctl/core/model.hpp"
#include "opalctl/core/session.hpp"

namespace opalctl::ports {

// The camera's control link: RAM boot, graph build, commands, console log.
class CameraPort {
   public:
    using LogSink = std::function<void(const std::string& line)>;
    virtual ~CameraPort() = default;

    // RAM-boots the firmware and builds the graph. Throws std::runtime_error
    // with the reason on failure. The sink receives firmware console lines,
    // possibly from another thread, until close().
    virtual void boot(const core::GraphSpec& graph, LogSink sink) = 0;
    // The node and port tables that boot() would send, one node per line.
    // Needs no camera.
    virtual std::string describeGraph(const core::GraphSpec& graph) = 0;
    virtual bool linkAlive() const = 0;
    virtual long previewFrames() const = 0;
    virtual core::Telemetry telemetry() const = 0;
    // The part of the picture sharpness is measured on, as fractions of the
    // frame (0..1).
    virtual void setFocusWindow(double x0, double y0, double x1, double y1) = 0;
    // Sends one control to the running camera. Throws if there is no
    // control channel in this session.
    virtual void apply(const core::ControlRequest& request) = 0;
    // Sets the scaler's output size, as the camera's own script does when
    // the host selects a video mode. Throws if this session cannot.
    virtual void scaler(int width, int height) = 0;
    // Ends the session. The camera resets and returns to flash boot.
    virtual void close() = 0;
};

// The USB bus as the kernel reports it.
class BusPort {
   public:
    virtual ~BusPort() = default;
    virtual core::BusState probe() = 0;
    // The software mode switch (EP0 00 F5 0DA1): the firmware hands control
    // back to the bootloader. Returns false if no camera could be addressed.
    virtual bool resetToBootloader() = 0;
};

// A consumer on the camera's UVC interface. Opening it is what starts the
// sensor (knowledge base 07, rule 1); its frame counter is the health signal.
class VideoPort {
   public:
    virtual ~VideoPort() = default;
    virtual std::optional<std::string> findNode() = 0;
    virtual void start(const std::string& node) = 0;  // throws on failure
    virtual long frames() const = 0;
    virtual core::ImageStats imageStats() const = 0;  // of a recent frame
    virtual void stop() = 0;
};

class RecorderPort {
   public:
    virtual ~RecorderPort() = default;
    virtual void record(const core::Event& e) = 0;
};

// Requests from a client program (decomposer). One text line in, one text
// line back; the transport is the adapter's business.
class CommandPort {
   public:
    using Handler = std::function<std::string(const std::string& line)>;
    virtual ~CommandPort() = default;
    // Serves every request that is waiting, without blocking.
    virtual void poll(const Handler& handler) = 0;
};

class ClockPort {
   public:
    virtual ~ClockPort() = default;
    virtual double monotonic() = 0;  // seconds
    virtual double wall() = 0;       // unix seconds
    virtual void sleep(double seconds) = 0;
    virtual bool stopRequested() = 0;
};

}  // namespace opalctl::ports
