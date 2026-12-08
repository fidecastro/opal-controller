#pragma once
// The package the camera keeps on its flash, read from a dump of that flash.
//
// An owner who wants to run the camera's firmware from RAM needs three files
// that only their own camera can supply: the firmware image, the sensor
// tuning and the detection network. All three sit in one package at 1 MiB
// into the flash (knowledge base 02). This module finds them in a dump; it
// never touches a camera. No IO: bytes in, bytes out, and the one thing the
// standard library cannot do (inflate) arrives as an argument.

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace opalctl::core {

using Bytes = std::vector<std::uint8_t>;

// Where the package starts in the flash.
constexpr std::size_t kFlashPackageOffset = 0x100000;

// The package's own checksum: h = 5381; h = h * 33 + byte (mod 2^32).
std::uint32_t djb2(const std::uint8_t* data, std::size_t size);

struct FlashSection {
    std::string name;
    std::uint32_t size = 0;
    std::uint32_t offset = 0;  // from the start of the package
    std::uint32_t checksum = 0;
    std::uint16_t type = 0;
};

// One entry of the package's asset index: a named range of `asset_storage`.
struct FlashAsset {
    std::string key;
    std::uint64_t offset = 0;
    std::uint64_t size = 0;
    std::uint64_t alignment = 0;
};

// The section table. Throws std::runtime_error, in words an owner can act
// on, if the dump holds no package or the table runs off its end.
std::vector<FlashSection> parseFlashSections(const Bytes& flash);

// The asset index (the `assets` section). Throws on anything unexpected.
std::vector<FlashAsset> parseAssetIndex(const Bytes& assets);

struct ExtractedFile {
    std::string name;  // the file name opalctl and decomposer expect
    Bytes data;
};

struct Extraction {
    std::vector<ExtractedFile> files;  // firmware.mvcmd, camTuning.bin, detection.blob
    std::vector<FlashSection> sections;
    // True if the package is the one this controller was developed and
    // measured against (the firmware that reports version 4.10 over USB).
    bool knownPackage = false;
};

// Inflates one zlib stream; throws if the stream is damaged.
using Inflate = std::function<Bytes(const std::uint8_t* data, std::size_t size)>;

// Everything `opalctl extract` does short of reading and writing files.
// Every section's checksum is verified before anything is taken from it.
Extraction extractFromFlash(const Bytes& flash, const Inflate& inflate);

}  // namespace opalctl::core
