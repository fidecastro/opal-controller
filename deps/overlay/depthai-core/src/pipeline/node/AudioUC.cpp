#include "depthai/pipeline/node/AudioMic.hpp"
#include "depthai/pipeline/node/UAC.hpp"

namespace dai {
namespace node {

// The port references must be registered: they are what puts a node's ports
// into the schema sent to the camera. The firmware rejects an audio node that
// arrives with an empty port table (fatal 'Node' '324' during graph build).
AudioMic::AudioMic(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId) : AudioMic(par, nodeId, std::make_unique<AudioMic::Properties>()) {}
AudioMic::AudioMic(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props)
    : NodeCRTP(par, nodeId, std::move(props)) {
    setOutputRefs({&out, &outBack});
    setInputRefs({&inputConfig});
}
UAC::UAC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId) : UAC(par, nodeId, std::make_unique<UAC::Properties>()) {}
UAC::UAC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props)
    : NodeCRTP(par, nodeId, std::move(props)) {
    setInputRefs({&input, &inputConfig});
}

}  // namespace node
}  // namespace dai
