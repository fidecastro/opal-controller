#include "depthai/pipeline/node/PDAF.hpp"

namespace dai {
namespace node {

// Ports and their queue settings are the shipped graph's (knowledge base 09).
// The shipped graph declares no "out" port, so that one stays unregistered.
PDAF::PDAF(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId) : PDAF(par, nodeId, std::make_unique<PDAF::Properties>()) {}
PDAF::PDAF(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props)
    : NodeCRTP(par, nodeId, std::move(props)) {
    setInputRefs({&inImg, &inPDAF, &inFD});
    setOutputRefs({&outCamCtrl});
}

}  // namespace node
}  // namespace dai
