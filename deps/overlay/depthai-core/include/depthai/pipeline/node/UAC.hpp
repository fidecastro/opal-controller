#pragma once

#include <depthai/pipeline/Node.hpp>
#include <depthai-shared/properties/UACProperties.hpp>

namespace dai {
namespace node {

class UAC : public NodeCRTP<Node, UAC, UACProperties> {
   public:
    constexpr static const char* NAME = "UAC";

    UAC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId);
    UAC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props);

    Input input{*this, "input", Input::Type::SReceiver, false, 4, true, {{DatatypeEnum::Buffer, true}}};
    Input inputConfig{*this, "inputConfig", Input::Type::SReceiver, false, 4, true, {{DatatypeEnum::Buffer, true}}};
};

}  // namespace node
}  // namespace dai
