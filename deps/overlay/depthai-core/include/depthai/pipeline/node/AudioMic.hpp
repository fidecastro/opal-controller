#pragma once

#include <depthai/pipeline/Node.hpp>
#include <depthai-shared/properties/AudioMicProperties.hpp>

namespace dai {
namespace node {

class AudioMic : public NodeCRTP<Node, AudioMic, AudioMicProperties> {
   public:
    constexpr static const char* NAME = "AudioMic";

    AudioMic(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId);
    AudioMic(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props);

    Output out{*this, "out", Output::Type::MSender, {{DatatypeEnum::Buffer, true}}};
    Output outBack{*this, "outBack", Output::Type::MSender, {{DatatypeEnum::Buffer, true}}};
    Input inputConfig{*this, "inputConfig", Input::Type::SReceiver, false, 4, true, {{DatatypeEnum::Buffer, true}}};
};

}  // namespace node
}  // namespace dai
