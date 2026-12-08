#pragma once

#include <depthai/pipeline/Node.hpp>
#include <depthai-shared/properties/ForkDetectionNetworkProperties.hpp>

namespace dai {
namespace node {

// Opal-fork DetectionNetwork: same node NAME (device dispatches on it),
// fork properties layout, flash-graph io (in; out NNData; passthrough).
class ForkDetectionNetwork : public NodeCRTP<Node, ForkDetectionNetwork, ForkDetectionNetworkProperties> {
   public:
    constexpr static const char* NAME = "DetectionNetwork";

    ForkDetectionNetwork(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId);
    ForkDetectionNetwork(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props);

    // Ports and queue settings as the shipped graph declares them.
    Input in{*this, "in", Input::Type::SReceiver, false, 1, true, {{DatatypeEnum::ImgFrame, true}, {DatatypeEnum::NNData, true}, {DatatypeEnum::Buffer, true}}};
    Input inConfig{*this, "inConfig", Input::Type::SReceiver, false, 5, true, {{DatatypeEnum::Buffer, true}}};
    Output out{*this, "out", Output::Type::MSender, {{DatatypeEnum::NNData, true}, {DatatypeEnum::Buffer, true}}};
    Output passthrough{*this, "passthrough", Output::Type::MSender, {{DatatypeEnum::ImgFrame, true}, {DatatypeEnum::Buffer, true}}};

    void setBlobPath(const std::string& path);
    void setBlob(OpenVINO::Blob blob);
};

}  // namespace node
}  // namespace dai
