#pragma once

#include <depthai/pipeline/Node.hpp>
#include <depthai-shared/properties/ForkXLinkOutProperties.hpp>

namespace dai {
namespace node {

class ForkXLinkOut : public NodeCRTP<Node, ForkXLinkOut, ForkXLinkOutProperties> {
   public:
    constexpr static const char* NAME = "XLinkOut";

    ForkXLinkOut(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId);
    ForkXLinkOut(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props);

    Input input{*this, "in", Input::Type::SReceiver, true, 8, true, {{DatatypeEnum::Buffer, true}}};

    void setStreamName(const std::string& name) { properties.streamName = name; }
    void setMetadataOnly(bool v) { properties.metadataOnly = v; }
};

}  // namespace node
}  // namespace dai
