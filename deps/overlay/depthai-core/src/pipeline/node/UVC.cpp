#include "depthai/pipeline/node/UVC.hpp"

namespace dai {
namespace node {

UVC::UVC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId) : UVC(par, nodeId, std::make_unique<UVC::Properties>()) {}
UVC::UVC(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props)
    : NodeCRTP(par, nodeId, std::move(props)) {
    setInputRefs({&in});
}

}  // namespace node
}  // namespace dai
