#include "depthai/pipeline/node/ForkXLinkOut.hpp"

namespace dai {
namespace node {

ForkXLinkOut::ForkXLinkOut(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId) : NodeCRTP(par, nodeId) {}
ForkXLinkOut::ForkXLinkOut(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props)
    : NodeCRTP(par, nodeId, std::move(props)) {}

}  // namespace node
}  // namespace dai
