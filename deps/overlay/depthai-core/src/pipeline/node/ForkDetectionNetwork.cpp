#include "depthai/pipeline/node/ForkDetectionNetwork.hpp"
#include "depthai/pipeline/AssetManager.hpp"

namespace dai {
namespace node {

ForkDetectionNetwork::ForkDetectionNetwork(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId)
    : ForkDetectionNetwork(par, nodeId, std::make_unique<ForkDetectionNetwork::Properties>()) {}
ForkDetectionNetwork::ForkDetectionNetwork(const std::shared_ptr<PipelineImpl>& par, int64_t nodeId, std::unique_ptr<Properties> props)
    : NodeCRTP(par, nodeId, std::move(props)) {
    setInputRefs({&in, &inConfig});
    setOutputRefs({&out, &passthrough});
}

void ForkDetectionNetwork::setBlobPath(const std::string& path) {
    setBlob(OpenVINO::Blob(path));
}

void ForkDetectionNetwork::setBlob(OpenVINO::Blob blob) {
    auto asset = assetManager.set("__blob", std::move(blob.data));
    properties.blobUri = asset->getRelativeUri();
    properties.blobSize = static_cast<std::uint32_t>(asset->data.size());
}

}  // namespace node
}  // namespace dai
