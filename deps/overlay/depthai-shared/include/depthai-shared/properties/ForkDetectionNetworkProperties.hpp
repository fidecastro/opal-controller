#pragma once

#include "depthai-shared/utility/Serialization.hpp"

namespace dai {

// Byte-exact replica of the Opal-fork DetectionNetworkProperties layout
// (13 members, decoded from the flash SBR node5 blob, 42B):
//   m1 u32 ??? (=1 in flash graph)
//   m2 u32 blobSize
//   m3 string blobUri
//   m4 u32 numFrames        (2)
//   m5 u32 numThreads       (1)
//   m6 u32 numNCEPerThread  (1)
//   m7 f32 confidenceThreshold (0.5)
//   m8 u32 ??? (=0)
//   m9 u8  ??? (=0)
//   m10 vector<string> classes (empty)
//   m11 map<string,?> anchor-ish (empty)
//   m12 f32 ??? (0.0)
//   m13 u8 ??? (=8)
struct ForkDetectionNetworkProperties : PropertiesSerializable<Properties, ForkDetectionNetworkProperties> {
    std::uint32_t field1 = 1;
    std::uint32_t blobSize = 0;
    std::string blobUri;
    std::uint32_t numFrames = 2;
    std::uint32_t numThreads = 1;
    std::uint32_t numNCEPerThread = 1;
    float confidenceThreshold = 0.5f;
    std::uint32_t field8 = 0;
    std::uint8_t field9 = 0;
    std::vector<std::string> classes;
    std::map<std::string, std::uint8_t> field11;
    float field12 = 0.0f;
    std::uint8_t field13 = 8;

    DEPTHAI_SERIALIZE(ForkDetectionNetworkProperties, field1, blobSize, blobUri, numFrames,
                      numThreads, numNCEPerThread, confidenceThreshold, field8, field9,
                      classes, field11, field12, field13);
};

}  // namespace dai
