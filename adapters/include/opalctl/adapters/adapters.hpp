#pragma once
// Concrete adapters. Their headers stay free of hardware includes so that
// cmd/ can wire them without pulling depthai or kernel headers along.

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "opalctl/core/flash_package.hpp"
#include "opalctl/ports/ports.hpp"

namespace opalctl::adapters {

// depthai-core 2.15.1 + depthai-shared d4200a6 (knowledge base 05).
class DepthaiCamera : public ports::CameraPort {
   public:
    DepthaiCamera();
    ~DepthaiCamera() override;
    void boot(const core::GraphSpec& graph, LogSink sink) override;
    std::string describeGraph(const core::GraphSpec& graph) override;
    bool linkAlive() const override;
    long previewFrames() const override;
    core::Telemetry telemetry() const override;
    void setFocusWindow(double x0, double y0, double x1, double y1) override;
    void apply(const core::ControlRequest& request) override;
    void scaler(int width, int height) override;
    void close() override;

   private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// sysfs for probing, libusb for the one control transfer.
class SysfsBus : public ports::BusPort {
   public:
    core::BusState probe() override;
    bool resetToBootloader() override;
};

// A V4L2 capture that reads and discards NV12 1080p frames.
class V4l2Video : public ports::VideoPort {
   public:
    ~V4l2Video() override;
    std::optional<std::string> findNode() override;
    void start(const std::string& node) override;
    long frames() const override { return frames_.load(); }
    core::ImageStats imageStats() const override;
    void stop() override;

   private:
    void loop();
    int fd_ = -1;
    void measure(const unsigned char* y);
    std::atomic<long> frames_{0};
    std::atomic<double> luma_{-1}, sharpness_{-1};
    unsigned width_ = 0, height_ = 0;
    std::atomic<bool> run_{false};
    std::thread thread_;
    struct Buffer {
        void* start;
        size_t length;
    };
    std::vector<Buffer> buffers_;
};

// One JSON object per line, flushed per event; safe from several threads.
class JsonlRecorder : public ports::RecorderPort {
   public:
    JsonlRecorder(const std::string& path, bool echo);
    ~JsonlRecorder() override;
    void record(const core::Event& e) override;

   private:
    std::mutex mutex_;
    FILE* file_ = nullptr;
    bool echo_;
};

// A Unix stream socket: one request line per connection, one reply line.
class UnixSocketCommands : public ports::CommandPort {
   public:
    explicit UnixSocketCommands(const std::string& path);  // throws on failure
    ~UnixSocketCommands() override;
    void poll(const Handler& handler) override;

   private:
    std::string path_;
    int fd_ = -1;
};

class SystemClock : public ports::ClockPort {
   public:
    SystemClock();  // installs SIGINT/SIGTERM handlers
    double monotonic() override;
    double wall() override;
    void sleep(double seconds) override;
    bool stopRequested() override;
};

// For `opalctl extract`: a flash dump in, the camera's three files out.
core::Bytes readWholeFile(const std::string& path);
// One zlib stream, its checksum verified. The matching core::Inflate.
core::Bytes inflateZlib(const std::uint8_t* data, std::size_t size);
// Refuses to replace an existing file unless told to; never leaves a
// partial file under the final name.
void writeNewFile(const std::string& path, const core::Bytes& data, bool overwrite);

}  // namespace opalctl::adapters
