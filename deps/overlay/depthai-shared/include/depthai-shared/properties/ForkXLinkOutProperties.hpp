#pragma once

#include "depthai-shared/utility/Serialization.hpp"

namespace dai {

// Opal-fork XLinkOutProperties: 3 members (flash schema blob of node 5):
// [f32 maxFpsLimit=-1][string streamName][bool metadataOnly]
struct ForkXLinkOutProperties : PropertiesSerializable<Properties, ForkXLinkOutProperties> {
    float maxFpsLimit = -1.0f;
    std::string streamName;
    bool metadataOnly = false;
    DEPTHAI_SERIALIZE(ForkXLinkOutProperties, maxFpsLimit, streamName, metadataOnly);
};

}  // namespace dai
