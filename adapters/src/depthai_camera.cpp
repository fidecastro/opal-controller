// The only translation unit that knows depthai exists.
//
// Graph constants are the shipped flash graph's own (knowledge base 09):
// camera mode, PDAF Kalman values, the supply-GPIO tables.

#include <atomic>
#include <stdexcept>
#include <algorithm>
#include <cstdlib>
#include <cstdint>
#include <string>
#include <vector>

#include <depthai/depthai.hpp>
#include <depthai/pipeline/node/AudioMic.hpp>
#include <depthai/pipeline/node/ForkDetectionNetwork.hpp>
#include <depthai/pipeline/node/PDAF.hpp>
#include <depthai/pipeline/node/UAC.hpp>
#include <depthai/pipeline/node/UVC.hpp>

#include "opalctl/adapters/adapters.hpp"

namespace opalctl::adapters {

namespace {

// opalctl starts sessions on USB 3. The frame indices are documented in
// docs/knowledge-base/02-flash-layout.md.
constexpr const char* kResizeScript = R"(
import time

usb3_sizes = {
    1: (3840, 2160),
    2: (2560, 1440),
    3: (1920, 1080),
    4: (1280, 720),
}
config = ImageManipConfig()
config.setKeepAspectRatio(True)
config.setFrameType(ImgFrame.Type.NV12)
previous_index = 99  # Not an index a host selects. What the firmware reports before a selection is not established, so the shipped starting value is kept.

while True:
    selected = config.getFrameIndex()
    if selected != previous_index:
        size = usb3_sizes.get(selected)
        if size is not None:
            config.setResize(size[0], size[1])
        node.io["out"].send(config)
        previous_index = selected
    time.sleep(0.1)
)";

dai::Pipeline buildGraph(const core::GraphSpec& g) {
    dai::Pipeline p;
    if(!g.tuningPath.empty()) p.setCameraTuningBlobPath(g.tuningPath);

    auto cam = p.create<dai::node::ColorCamera>();
    cam->setBoardSocket(dai::CameraBoardSocket::RGB);
    cam->setResolution(dai::ColorCameraProperties::SensorResolution::THE_4_K);
    cam->setFps(30);
    // The shipped 300x300 preview. The detection network and the PDAF node
    // take it, and host autofocus measures sharpness on it.
    const bool pdafNode = g.autofocus == core::Autofocus::Pdaf;
    const bool hostFocus = g.autofocus == core::Autofocus::Host && g.control;
    cam->setPreviewSize(300, 300);
    // The shipped graph's preview is planar; the host library's default is
    // interleaved, which the detection network logs as a mismatch on every
    // frame ("Input image is interleaved (HWC), NN specifies planar (CHW)").
    cam->setInterleaved(false);
    // The rest of the camera's settings are the shipped graph's, read from
    // the pipeline stored in the firmware image and matched byte for byte
    // (opalctl graph prints ours for comparison):
    //  - the sensor's own autofocus is switched off and the lens seeded at
    //    130. Whoever focuses - the PDAF node or the host - then has the
    //    lens to itself. Left unset, the firmware's default mode competes.
    //  - anti-banding is set off explicitly.
    //  - the picture is rotated 180 degrees, the way the module is mounted.
    //  - the raw output carries metadata only: it exists to give the PDAF
    //    node its phase data, not 4K frames.
    cam->initialControl.setAutoFocusMode(dai::CameraControl::AutoFocusMode::OFF);
    cam->initialControl.setManualFocus(130);
    cam->initialControl.setAntiBandingMode(dai::CameraControl::AntiBandingMode::OFF);
    cam->setImageOrientation(dai::CameraImageOrientation::ROTATE_180_DEG);
    cam->properties.rawStreamMetadataOnly = true;

    // The scaler starts out configured for the picture the video interface
    // sends, 1920x1080 NV12, as shipped. The script only changes it when the
    // host picks another size. Unconfigured, it passes the sensor's 4K
    // frames straight to the video output until the script's first message
    // arrives - on every stream start.
    auto manip = p.create<dai::node::ImageManip>();
    manip->initialConfig.setResize(1920, 1080);
    manip->initialConfig.setFrameType(dai::RawImgFrame::Type::NV12);
    manip->setMaxOutputFrameSize(3840 * 2160 * 3);
    auto script = p.create<dai::node::Script>();
    script->setScript(kResizeScript);
    script->setProcessor(dai::ProcessorType::LEON_CSS);  // as shipped

    const std::unordered_map<int, int> down{{34, 0}, {37, 0}, {58, 0}}, up{{34, 1}, {37, 1}, {58, 1}};
    auto uvc = p.create<dai::node::UVC>();
    uvc->setGpiosOnInit(down);
    uvc->setGpiosOnStreamOn(up);
    uvc->setGpiosOnStreamOff(g.holdSensorPower ? up : down);

    cam->isp.link(manip->inputImage);
    script->outputs["out"].link(manip->inputConfig);
    manip->out.link(uvc->in);
    manip->inputImage.setBlocking(false);  // as shipped; the host library's default blocks

    // The shipped graph's detection network, in every configuration. Its
    // detections only matter to the PDAF node, but the graph is not stable
    // without it: with the network absent, the session died on every second
    // stream start (8 of 16 at a one-second gap, with or without the PDAF
    // node); with it present, none of 24 did.
    std::shared_ptr<dai::node::ForkDetectionNetwork> detection;
    if(!g.detectionBlobPath.empty()) {
        detection = p.create<dai::node::ForkDetectionNetwork>();
        detection->setBlobPath(g.detectionBlobPath);
        cam->preview.link(detection->in);
    }


    if(pdafNode) {
        auto pdaf = p.create<dai::node::PDAF>();
        pdaf->setNumFramesToSkip(3);
        pdaf->setRefocusBoundsMin(110);
        pdaf->setRefocusBoundsMax(206);
        pdaf->setRefocusResetValue(136);
        pdaf->setPdafFilterThreshold(4.0f);
        pdaf->setPdafDefaultFocusValue(130);
        pdaf->setPdafKalmanInitVal(130.0f);
        pdaf->setPdafKalmanMeasErr(1.0f);
        pdaf->setPdafKalmanEstErr(1.0f);
        pdaf->setPdafKalmanProcNoise(0.05f);
        cam->preview.link(pdaf->inImg);
        cam->raw.link(pdaf->inPDAF);
        pdaf->outCamCtrl.link(cam->inputControl);
        if(detection) detection->out.link(pdaf->inFD);
    }

    if(g.preview) {
        auto xout = p.create<dai::node::XLinkOut>();
        xout->setStreamName("prev");
        xout->setMetadataOnly(g.previewMetadataOnly && !hostFocus);
        // A High-Speed link cannot carry the preview at full rate next to the video.
        if(hostFocus && g.usb2) xout->setFpsLimit(8);
        cam->preview.link(xout->input);
    }

    if(g.control) {
        auto xin = p.create<dai::node::XLinkIn>();
        xin->setStreamName("ctrl");
        xin->setMaxDataSize(200);
        xin->out.link(cam->inputControl);
        // Not in the camera's own graph: a second sender to the scaler's
        // configuration, beside the script. It lets a client empty the video
        // sender before closing a stream (Service: "drain" and "resume").
        // With it present and unused the camera behaved as without it.
        auto scalerIn = p.create<dai::node::XLinkIn>();
        scalerIn->setStreamName("scaler");
        scalerIn->setMaxDataSize(1024);
        scalerIn->out.link(manip->inputConfig);
    }
    if(g.microphoneNodes) {
        const int v = g.microphoneVariant;
        std::shared_ptr<dai::node::AudioMic> mic;
        std::shared_ptr<dai::node::UAC> uac;
        if(v != 2) mic = p.create<dai::node::AudioMic>();
        // The shipped microphone gain. The host library's default is 1,
        // which is why the microphone was faint under this controller.
        if(mic) mic->properties.initialConfig.config.micGain = 28.0f;
        if(v != 1) uac = p.create<dai::node::UAC>();
        if(v == 0) mic->out.link(uac->input);
    }
    return p;
}

}  // namespace

struct DepthaiCamera::Impl {
    std::unique_ptr<dai::Device> device;
    std::shared_ptr<dai::DataOutputQueue> preview;
    std::shared_ptr<dai::DataInputQueue> control;
    std::shared_ptr<dai::DataInputQueue> scaler;
    std::atomic<long> previewFrames{0};
    std::atomic<int> lens{-1}, exposureUs{-1}, iso{-1};
    std::atomic<double> sharpness{-1}, luma{-1};
    // The focus window, in thousandths of the frame.
    std::atomic<int> wx0{250}, wy0{250}, wx1{750}, wy1{750};
};

namespace {
// Mean absolute Laplacian and mean level of one 8-bit plane inside a window:
// how much fine detail the picture holds there, and how bright it is.
void measurePlane(const std::uint8_t* plane, int w, int h, int stride, int pixelStep, int x0, int y0, int x1, int y1, double& sharpness, double& luma) {
    x0 = std::max(1, x0), y0 = std::max(1, y0);
    x1 = std::min(w - 1, x1), y1 = std::min(h - 1, y1);
    if(x1 - x0 < 8 || y1 - y0 < 8) {
        x0 = w / 4, x1 = 3 * w / 4, y0 = h / 4, y1 = 3 * h / 4;
    }
    long lap = 0, sum = 0, n = 0;
    for(int y = y0; y < y1; y++) {
        const std::uint8_t* row = plane + static_cast<std::ptrdiff_t>(y) * stride;
        for(int x = x0; x < x1; x++) {
            const std::uint8_t* p = row + static_cast<std::ptrdiff_t>(x) * pixelStep;
            const int c = p[0];
            lap += std::abs(4 * c - p[-pixelStep] - p[pixelStep] - p[-stride] - p[stride]);
            sum += c;
            n++;
        }
    }
    sharpness = n ? static_cast<double>(lap) / n : -1;
    luma = n ? static_cast<double>(sum) / n : -1;
}
}  // namespace

DepthaiCamera::DepthaiCamera() : impl_(std::make_unique<Impl>()) {}
DepthaiCamera::~DepthaiCamera() { close(); }

void DepthaiCamera::boot(const core::GraphSpec& g, LogSink sink) {
    close();
    impl_->previewFrames = 0;
    const auto pipeline = buildGraph(g);

    auto infos = dai::Device::getAllAvailableDevices();
    if(infos.empty()) throw std::runtime_error("no camera found by the host library");

    // Boot first, attach the console, then build: the sensor bring-up lines
    // (MIPI start, MIPI timeout) are printed during the build.
    // The host library takes the watchdog timeout from the environment; a
    // value already set there by the user wins.
    ::setenv("DEPTHAI_WATCHDOG", std::to_string(g.watchdogMs).c_str(), 0);
    impl_->device = std::make_unique<dai::Device>(pipeline.getOpenVINOVersion(), infos[0], g.usb2, g.firmwarePath);
    impl_->device->setLogLevel(g.firmwareLog == "off" ? dai::LogLevel::OFF : g.firmwareLog == "warn" ? dai::LogLevel::WARN : dai::LogLevel::DEBUG);
    impl_->device->setLogOutputLevel(dai::LogLevel::OFF);
    impl_->device->addLogCallback([sink](dai::LogMessage m) { sink(m.payload); });

    if(!impl_->device->startPipeline(pipeline)) throw std::runtime_error("startPipeline returned false");

    if(!g.preview) {
        if(g.control) impl_->control = impl_->device->getInputQueue("ctrl", 4, false);
        if(g.control) impl_->scaler = impl_->device->getInputQueue("scaler", 4, false);
        return;
    }
    impl_->preview = impl_->device->getOutputQueue("prev", 8, false);
    impl_->lens = impl_->exposureUs = impl_->iso = -1;
    impl_->sharpness = impl_->luma = -1;
    impl_->preview->addCallback([this](std::shared_ptr<dai::ADatatype> msg) {
        impl_->previewFrames++;
        // The preview stream carries no pixels by default, but every frame's
        // metadata says what the sensor and lens were set to.
        if(const auto raw = msg ? std::dynamic_pointer_cast<dai::RawImgFrame>(msg->getRaw()) : nullptr) {
            impl_->lens = raw->cam.lensPosition;
            impl_->exposureUs = static_cast<int>(raw->cam.exposureTimeUs);
            impl_->iso = static_cast<int>(raw->cam.sensitivityIso);
            // With pixels: measure the green plane (planar BGR) or the green
            // samples (interleaved) inside the focus window.
            const int w = static_cast<int>(raw->fb.width), h = static_cast<int>(raw->fb.height);
            if(w > 16 && h > 16 && raw->data.size() >= static_cast<std::size_t>(w) * h * 3) {
                const bool interleaved = raw->fb.type == dai::RawImgFrame::Type::BGR888i || raw->fb.type == dai::RawImgFrame::Type::RGB888i;
                const std::uint8_t* green = interleaved ? raw->data.data() + 1 : raw->data.data() + static_cast<std::size_t>(w) * h;
                double sharp = -1, level = -1;
                measurePlane(green, w, h, interleaved ? w * 3 : w, interleaved ? 3 : 1, impl_->wx0 * w / 1000, impl_->wy0 * h / 1000, impl_->wx1 * w / 1000,
                             impl_->wy1 * h / 1000, sharp, level);
                impl_->sharpness = sharp;
                impl_->luma = level;
            }
        }
    });
    if(g.control) impl_->control = impl_->device->getInputQueue("ctrl", 4, false);
    if(g.control) impl_->scaler = impl_->device->getInputQueue("scaler", 4, false);
}

std::string DepthaiCamera::describeGraph(const core::GraphSpec& g) {
    const auto schema = buildGraph(g).getPipelineSchema();
    std::string out;
    for(const auto& [id, n] : schema.nodes) {
        out += std::to_string(id) + " " + n.name + "  properties " + std::to_string(n.properties.size()) + " B  ports " + std::to_string(n.ioInfo.size()) + "\n";
        // The serialized properties, for byte comparison with the shipped graph.
        static const char* digits = "0123456789abcdef";
        out += "    hex ";
        for(const auto b : n.properties) {
            out += digits[b >> 4];
            out += digits[b & 15];
        }
        out += "\n";
        for(const auto& [key, io] : n.ioInfo) {
            out += "    " + (io.group.empty() ? "" : io.group + ".") + io.name + "  blocking=" + std::to_string(io.blocking) + " queue=" + std::to_string(io.queueSize)
                   + " type=" + std::to_string(static_cast<int>(io.type)) + "\n";
        }
    }
    for(const auto& c : schema.connections) {
        out += "  " + std::to_string(c.node1Id) + "." + c.node1Output + " -> " + std::to_string(c.node2Id) + "." + c.node2Input + "\n";
    }
    return out;
}

bool DepthaiCamera::linkAlive() const {
    return impl_->device && !impl_->device->isClosed();
}

long DepthaiCamera::previewFrames() const {
    return impl_->previewFrames.load();
}

core::Telemetry DepthaiCamera::telemetry() const {
    return {impl_->previewFrames.load(), impl_->lens.load(), impl_->exposureUs.load(), impl_->iso.load(), impl_->sharpness.load(), impl_->luma.load()};
}

void DepthaiCamera::setFocusWindow(double x0, double y0, double x1, double y1) {
    const auto clamp = [](double v) { return static_cast<int>(std::max(0.0, std::min(1.0, v)) * 1000); };
    impl_->wx0 = clamp(x0), impl_->wy0 = clamp(y0), impl_->wx1 = clamp(x1), impl_->wy1 = clamp(y1);
}

void DepthaiCamera::apply(const core::ControlRequest& r) {
    if(!impl_->control) throw std::runtime_error("no control channel in this session");
    using CC = dai::CameraControl;
    // The firmware's enums are in the same order as the core's name lists,
    // which start with "off" (EffectMode::OFF and SceneMode::UNSUPPORTED = 0).
    const auto indexOf = [](const std::vector<std::string>& names, const std::string& n) {
        for(std::size_t i = 0; i < names.size(); i++) {
            if(names[i] == n) return static_cast<int>(i);
        }
        throw std::runtime_error("unknown name " + n);
    };
    CC c;
    switch(r.kind) {
        case core::ControlKind::ManualFocus:
            c.setAutoFocusMode(CC::AutoFocusMode::OFF);
            c.setManualFocus(static_cast<std::uint8_t>(r.a));
            break;
        case core::ControlKind::AutoFocus:
            c.setAutoFocusMode(CC::AutoFocusMode::CONTINUOUS_VIDEO);
            c.setAutoFocusTrigger();
            break;
        case core::ControlKind::ManualWhiteBalance:
            c.setManualWhiteBalance(r.a);
            break;
        case core::ControlKind::AutoWhiteBalance:
            c.setAutoWhiteBalanceMode(CC::AutoWhiteBalanceMode::AUTO);
            break;
        case core::ControlKind::Effect:
            c.setEffectMode(static_cast<CC::EffectMode>(indexOf(core::effectNames(), r.name)));
            break;
        case core::ControlKind::Scene:
            c.setSceneMode(static_cast<CC::SceneMode>(indexOf(core::sceneNames(), r.name)));
            break;
        case core::ControlKind::FocusRegion:
            c.setAutoFocusMode(CC::AutoFocusMode::AUTO);
            c.setAutoFocusRegion(static_cast<std::uint16_t>(r.a), static_cast<std::uint16_t>(r.b), static_cast<std::uint16_t>(r.c), static_cast<std::uint16_t>(r.d));
            c.setAutoFocusTrigger();
            break;
        case core::ControlKind::ExposureRegion:
            c.setAutoExposureRegion(static_cast<std::uint16_t>(r.a), static_cast<std::uint16_t>(r.b), static_cast<std::uint16_t>(r.c), static_cast<std::uint16_t>(r.d));
            break;
    }
    impl_->control->send(c);
}

void DepthaiCamera::scaler(int width, int height) {
    if(!impl_->scaler) throw std::runtime_error("no control channel in this session");
    // The same message the script sends for a video mode.
    dai::ImageManipConfig c;
    c.setKeepAspectRatio(true);
    c.setFrameType(dai::RawImgFrame::Type::NV12);
    c.setResize(width, height);
    impl_->scaler->send(c);
}

void DepthaiCamera::close() {
    impl_->preview.reset();
    impl_->control.reset();
    impl_->scaler.reset();
    impl_->device.reset();
}

}  // namespace opalctl::adapters
