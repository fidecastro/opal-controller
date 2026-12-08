#pragma once

#include <depthai/pipeline/Node.hpp>
#include <depthai-shared/properties/PDAFProperties.hpp>

namespace dai {
namespace node {

class PDAF : public NodeCRTP<Node, PDAF, PDAFProperties> {
   public:
    constexpr static const char* NAME = "PDAF";

    PDAF(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId);
    PDAF(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props);

    Input inImg{*this, "inImg", Input::Type::SReceiver, true, 8, true, {{DatatypeEnum::ImgFrame, true}}};
    Input inPDAF{*this, "inPDAF", Input::Type::SReceiver, false, 1, true, {{DatatypeEnum::ImgFrame, true}}};
    Input inFD{*this, "inFD", Input::Type::SReceiver, false, 1, true, {{DatatypeEnum::NNData, true}, {DatatypeEnum::ImgFrame, true}, {DatatypeEnum::Buffer, true}}};
    Output outCamCtrl{*this, "outCamCtrl", Output::Type::MSender, {{DatatypeEnum::CameraControl, true}}};
    Output out{*this, "out", Output::Type::MSender, {{DatatypeEnum::Buffer, true}}};

    void setNumFramesToSkip(std::uint32_t v) { properties.numFramesToSkip = v; }
    void setPdafFilterThreshold(float v) { properties.pdafFilterThreshold = v; }
    void setPdafDefaultFocusValue(std::uint8_t v) { properties.defaultFocusValue = v; }
    void setPdafKalmanInitVal(float v) { properties.kalmanInitValue = v; }
    void setPdafKalmanMeasErr(float v) { properties.kalmanMeasurementError = v; }
    void setPdafKalmanEstErr(float v) { properties.kalmanEstimationError = v; }
    void setPdafKalmanProcNoise(float v) { properties.kalmanProcessNoise = v; }
    void setRefocusBoundsMin(std::uint8_t v) { properties.refocusBoundsMin = v; }
    void setRefocusBoundsMax(std::uint8_t v) { properties.refocusBoundsMax = v; }
    void setRefocusResetValue(std::uint8_t v) { properties.refocusResetValue = v; }
};

}  // namespace node
}  // namespace dai
