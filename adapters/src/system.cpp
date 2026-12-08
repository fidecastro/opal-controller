// Kernel-facing adapters: the USB bus (sysfs + one libusb control transfer),
// the UVC consumer (V4L2), the JSONL recorder and the system clock.

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <thread>

#include <fcntl.h>
#include <libusb-1.0/libusb.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "opalctl/adapters/adapters.hpp"

namespace fs = std::filesystem;

namespace opalctl::adapters {

namespace {

constexpr unsigned kVendor = 0x03E7;

std::string readAttr(const fs::path& p) {
    std::ifstream f(p);
    std::string s;
    std::getline(f, s);
    return s;
}

unsigned hexAttr(const fs::path& p) {
    const auto s = readAttr(p);
    return s.empty() ? 0 : static_cast<unsigned>(std::stoul(s, nullptr, 16));
}

int xioctl(int fd, unsigned long req, void* arg) {
    int r;
    do r = ioctl(fd, req, arg);
    while(r == -1 && errno == EINTR);
    return r;
}

std::atomic<bool> gStop{false};
void onSignal(int) { gStop = true; }

}  // namespace

// ---------------------------------------------------------------- bus -----

core::BusState SysfsBus::probe() {
    core::BusState best;
    std::error_code ec;
    for(const auto& e : fs::directory_iterator("/sys/bus/usb/devices", ec)) {
        const auto dir = e.path();
        if(!fs::exists(dir / "idVendor", ec) || hexAttr(dir / "idVendor") != kVendor) continue;
        const auto p = core::classify(hexAttr(dir / "idProduct"), hexAttr(dir / "bcdDevice"));
        if(p == core::Personality::Absent) continue;
        best.personality = p;
        best.port = dir.filename().string();
        const auto speed = readAttr(dir / "speed");
        best.speedMbps = speed.empty() ? 0 : std::atoi(speed.c_str());
        const auto connected = readAttr(dir / "power" / "connected_duration");  // milliseconds
        best.connectedSeconds = connected.empty() ? -1 : std::atof(connected.c_str()) / 1000.0;
    }
    return best;
}

bool SysfsBus::resetToBootloader() {
    libusb_context* ctx = nullptr;
    if(libusb_init(&ctx) != 0) return false;
    bool sent = false;
    for(unsigned pid : {0xF63Du, 0xF63Bu}) {
        libusb_device_handle* h = libusb_open_device_with_vid_pid(ctx, kVendor, pid);
        if(!h) continue;
        // The transfer failing with "no device" is the camera obeying.
        libusb_control_transfer(h, 0x00, 0xF5, 0x0DA1, 0, nullptr, 0, 1000);
        libusb_close(h);
        sent = true;
        break;
    }
    libusb_exit(ctx);
    return sent;
}

// -------------------------------------------------------------- video -----

V4l2Video::~V4l2Video() { stop(); }

std::optional<std::string> V4l2Video::findNode() {
    std::error_code ec;
    for(const auto& e : fs::directory_iterator("/sys/class/video4linux", ec)) {
        const auto dir = e.path();
        if(readAttr(dir / "index") != "0") continue;
        // device -> the USB interface; its parent is the USB device.
        const auto usb = fs::canonical(dir / "device", ec).parent_path();
        if(ec || !fs::exists(usb / "idVendor", ec)) continue;
        if(hexAttr(usb / "idVendor") != kVendor) continue;
        return "/dev/" + dir.filename().string();
    }
    return std::nullopt;
}

void V4l2Video::start(const std::string& node) {
    stop();
    frames_ = 0;
    fd_ = ::open(node.c_str(), O_RDWR | O_NONBLOCK);
    if(fd_ < 0) throw std::runtime_error("open " + node + ": " + std::strerror(errno));
    auto fail = [&](const char* what) {
        const std::string msg = std::string(what) + ": " + std::strerror(errno);
        stop();
        throw std::runtime_error(msg);
    };

    v4l2_format fmt{};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    fmt.fmt.pix.width = 1920;
    fmt.fmt.pix.height = 1080;
    fmt.fmt.pix.pixelformat = V4L2_PIX_FMT_NV12;
    fmt.fmt.pix.field = V4L2_FIELD_NONE;
    if(xioctl(fd_, VIDIOC_S_FMT, &fmt) < 0) fail("VIDIOC_S_FMT");
    width_ = fmt.fmt.pix.width;
    height_ = fmt.fmt.pix.height;
    luma_ = -1;
    sharpness_ = -1;

    v4l2_requestbuffers req{};
    req.count = 4;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    req.memory = V4L2_MEMORY_MMAP;
    if(xioctl(fd_, VIDIOC_REQBUFS, &req) < 0) fail("VIDIOC_REQBUFS");
    for(unsigned i = 0; i < req.count; i++) {
        v4l2_buffer b{};
        b.type = req.type;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = i;
        if(xioctl(fd_, VIDIOC_QUERYBUF, &b) < 0) fail("VIDIOC_QUERYBUF");
        void* m = mmap(nullptr, b.length, PROT_READ | PROT_WRITE, MAP_SHARED, fd_, b.m.offset);
        if(m == MAP_FAILED) fail("mmap");
        buffers_.push_back({m, b.length});
        if(xioctl(fd_, VIDIOC_QBUF, &b) < 0) fail("VIDIOC_QBUF");
    }
    int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
    if(xioctl(fd_, VIDIOC_STREAMON, &type) < 0) fail("VIDIOC_STREAMON");

    run_ = true;
    thread_ = std::thread([this] { loop(); });
}

void V4l2Video::loop() {
    while(run_) {
        pollfd p{fd_, POLLIN, 0};
        const int n = poll(&p, 1, 200);
        if(n <= 0) continue;
        if(p.revents & (POLLERR | POLLHUP | POLLNVAL)) break;  // device gone
        v4l2_buffer b{};
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        b.memory = V4L2_MEMORY_MMAP;
        if(xioctl(fd_, VIDIOC_DQBUF, &b) < 0) {
            if(errno == EAGAIN) continue;
            break;
        }
        if(!(b.flags & V4L2_BUF_FLAG_ERROR) && b.bytesused > 0) {
            // Measure about twice a second; the rest are only counted.
            if(frames_ % 15 == 0 && b.index < buffers_.size() && b.bytesused >= width_ * height_) {
                measure(static_cast<const unsigned char*>(buffers_[b.index].start));
            }
            frames_++;
        }
        if(xioctl(fd_, VIDIOC_QBUF, &b) < 0) break;
    }
}

core::ImageStats V4l2Video::imageStats() const {
    return {luma_.load(), sharpness_.load()};
}

// Mean luma over the frame and mean absolute Laplacian over its central half,
// both on every second pixel of the Y plane.
void V4l2Video::measure(const unsigned char* y) {
    const unsigned w = width_, h = height_;
    if(w < 16 || h < 16) return;
    unsigned long long lumaSum = 0, lumaN = 0, lapSum = 0, lapN = 0;
    for(unsigned r = 0; r < h; r += 4) {
        for(unsigned c = 0; c < w; c += 4) {
            lumaSum += y[r * w + c];
            lumaN++;
        }
    }
    for(unsigned r = h / 4; r < h * 3 / 4; r += 2) {
        const unsigned char* p = y + r * w;
        for(unsigned c = w / 4; c < w * 3 / 4; c += 2) {
            // Rows above and below through pointers: c - w would wrap, both
            // being unsigned.
            const int lap = 4 * p[c] - p[c - 1] - p[c + 1] - (p - w)[c] - (p + w)[c];
            lapSum += lap < 0 ? -lap : lap;
            lapN++;
        }
    }
    luma_ = static_cast<double>(lumaSum) / lumaN;
    sharpness_ = static_cast<double>(lapSum) / lapN;
}

void V4l2Video::stop() {
    run_ = false;
    if(thread_.joinable()) thread_.join();
    if(fd_ >= 0) {
        int type = V4L2_BUF_TYPE_VIDEO_CAPTURE;
        xioctl(fd_, VIDIOC_STREAMOFF, &type);
        for(auto& b : buffers_) munmap(b.start, b.length);
        ::close(fd_);
    }
    buffers_.clear();
    fd_ = -1;
}

// ----------------------------------------------------------- recorder -----

JsonlRecorder::JsonlRecorder(const std::string& path, bool echo) : echo_(echo) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    file_ = std::fopen(path.c_str(), "a");
    if(!file_) throw std::runtime_error("cannot open " + path + ": " + std::strerror(errno));
}

JsonlRecorder::~JsonlRecorder() {
    if(file_) std::fclose(file_);
}

void JsonlRecorder::record(const core::Event& e) {
    const auto line = core::toJsonLine(e);
    std::lock_guard<std::mutex> lock(mutex_);
    std::fputs(line.c_str(), file_);
    std::fputc('\n', file_);
    std::fflush(file_);
    if(echo_ && e.kind != "log") std::fprintf(stderr, "%s\n", line.c_str());
}

// ----------------------------------------------------------- commands -----

UnixSocketCommands::UnixSocketCommands(const std::string& path) : path_(path) {
    std::error_code ec;
    fs::create_directories(fs::path(path).parent_path(), ec);
    sockaddr_un addr{};
    addr.sun_family = AF_UNIX;
    if(path.size() >= sizeof addr.sun_path) throw std::runtime_error("socket path too long: " + path);
    std::strncpy(addr.sun_path, path.c_str(), sizeof addr.sun_path - 1);
    // A socket file left by a dead instance is stale if nothing answers it.
    const int probe = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if(probe >= 0) {
        const bool alive = ::connect(probe, reinterpret_cast<sockaddr*>(&addr), sizeof addr) == 0;
        ::close(probe);
        if(alive) throw std::runtime_error("another opalctl is serving " + path);
    }
    ::unlink(path.c_str());
    fd_ = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if(fd_ < 0) throw std::runtime_error(std::string("socket: ") + std::strerror(errno));
    if(::bind(fd_, reinterpret_cast<sockaddr*>(&addr), sizeof addr) < 0 || ::listen(fd_, 8) < 0) {
        const std::string msg = std::string("bind ") + path + ": " + std::strerror(errno);
        ::close(fd_);
        fd_ = -1;
        throw std::runtime_error(msg);
    }
    ::chmod(path.c_str(), 0600);
}

UnixSocketCommands::~UnixSocketCommands() {
    if(fd_ >= 0) {
        ::close(fd_);
        ::unlink(path_.c_str());
    }
}

void UnixSocketCommands::poll(const Handler& handler) {
    for(;;) {
        const int c = ::accept4(fd_, nullptr, nullptr, SOCK_CLOEXEC);
        if(c < 0) return;  // nobody waiting
        // A client that connects and says nothing must not hold the service.
        timeval tv{0, 300000};
        setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
        setsockopt(c, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
        std::string line;
        char ch;
        while(line.size() < 256 && ::read(c, &ch, 1) == 1 && ch != '\n') line.push_back(ch);
        if(!line.empty() && line.back() == '\r') line.pop_back();
        const std::string reply = handler(line) + "\n";
        // MSG_NOSIGNAL: a client that gave up waiting (the boot blocks this
        // loop for seconds) has closed its end, and a plain write to it
        // would kill the service with SIGPIPE.
        ssize_t ignored = ::send(c, reply.data(), reply.size(), MSG_NOSIGNAL);
        (void)ignored;
        ::close(c);
    }
}

// -------------------------------------------------------------- clock -----

SystemClock::SystemClock() {
    std::signal(SIGPIPE, SIG_IGN);
    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);
}

double SystemClock::monotonic() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

double SystemClock::wall() {
    return std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
}

void SystemClock::sleep(double seconds) {
    std::this_thread::sleep_for(std::chrono::duration<double>(seconds));
}

bool SystemClock::stopRequested() {
    return gStop.load();
}

}  // namespace opalctl::adapters
