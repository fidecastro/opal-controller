#pragma once

#include "depthai-shared/utility/Serialization.hpp"

namespace dai {

struct PDAFProperties : PropertiesSerializable<Properties, PDAFProperties> {
    std::uint32_t numFramesToSkip = 0;
    std::uint8_t refocusBoundsMin = 0;
    std::uint8_t refocusBoundsMax = 0;
    std::uint8_t refocusResetValue = 0;
    float pdafFilterThreshold = 0;
    std::uint8_t defaultFocusValue = 0;
    float kalmanInitValue = 0;
    float kalmanMeasurementError = 0;
    float kalmanEstimationError = 0;
    float kalmanProcessNoise = 0;
    /* nlohmann needed by shared json path */
    DEPTHAI_SERIALIZE(PDAFProperties, numFramesToSkip, refocusBoundsMin, refocusBoundsMax,
                      refocusResetValue, pdafFilterThreshold, defaultFocusValue, kalmanInitValue,
                      kalmanMeasurementError, kalmanEstimationError, kalmanProcessNoise);
};

}  // namespace dai
