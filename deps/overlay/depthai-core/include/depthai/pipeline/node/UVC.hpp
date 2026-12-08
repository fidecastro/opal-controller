#pragma once

#include <depthai/pipeline/Node.hpp>
#include <depthai-shared/properties/UVCProperties.hpp>

namespace dai {
namespace node {

class UVC : public NodeCRTP<Node, UVC, UVCProperties> {
   public:
    constexpr static const char* NAME = "UVC";

    UVC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId);
    UVC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props);

    Input in{*this, "in", Input::Type::SReceiver, true, 8, {{DatatypeEnum::ImgFrame, true}}};

    void setGpiosOnInit(const std::unordered_map<int, int>& l) {
        properties.gpioInit = l;
    }
    void setGpiosOnStreamOn(const std::unordered_map<int, int>& l) {
        properties.gpioStreamOn = l;
    }
    void setGpiosOnStreamOff(const std::unordered_map<int, int>& l) {
        properties.gpioStreamOff = l;
    }
};

}  // namespace node
}  // namespace dai
