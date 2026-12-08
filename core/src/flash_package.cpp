#include "opalctl/core/flash_package.hpp"

#include <stdexcept>

namespace opalctl::core {

namespace {

constexpr std::size_t kEntrySize = 30;  // name[16] size offset checksum type
constexpr std::size_t kMaxSections = 24;

std::uint32_t u32(const Bytes& b, std::size_t at) {
    return static_cast<std::uint32_t>(b[at]) | static_cast<std::uint32_t>(b[at + 1]) << 8 |
           static_cast<std::uint32_t>(b[at + 2]) << 16 | static_cast<std::uint32_t>(b[at + 3]) << 24;
}

// The package as measured on the camera this controller was developed with.
struct Known {
    const char* name;
    std::uint32_t size;
    std::uint32_t checksum;
};
constexpr Known kKnown[] = {
    {"__firmware", 9964516, 0xdb7942c2},
    {"pipeline", 1519, 0xefcbc8ee},
    {"assets", 92, 0x8c0e4e54},
    {"asset_storage", 1541406, 0xa03e3321},
};

const FlashSection& section(const std::vector<FlashSection>& all, const std::string& name) {
    for(const auto& s : all)
        if(s.name == name) return s;
    throw std::runtime_error("the package on this flash has no '" + name + "' section");
}

// A reader for the few shapes of the firmware's serialization (libnop,
// knowledge base 06) that the asset index uses.
class Reader {
   public:
    explicit Reader(const Bytes& b) : b_(b) {}

    std::uint8_t byte() {
        if(at_ >= b_.size()) throw std::runtime_error("the asset index ends early");
        return b_[at_++];
    }
    void expect(std::uint8_t prefix, const char* what) {
        if(byte() != prefix) throw std::runtime_error(std::string("the asset index is not laid out as expected (") + what + ")");
    }
    std::uint64_t integer() {
        const std::uint8_t p = byte();
        if(p < 0x80) return p;
        int width = 0;
        switch(p) {
            case 0x80: width = 1; break;
            case 0x81: width = 2; break;
            case 0x82: width = 4; break;
            case 0x83: width = 8; break;
            default: throw std::runtime_error("the asset index holds a number in an unexpected form");
        }
        std::uint64_t v = 0;
        for(int i = 0; i < width; i++) v |= static_cast<std::uint64_t>(byte()) << (8 * i);
        return v;
    }
    std::string string() {
        expect(0xbd, "string");
        const std::uint64_t n = integer();
        if(n > b_.size() - at_) throw std::runtime_error("the asset index ends early");
        std::string s(b_.begin() + static_cast<std::ptrdiff_t>(at_), b_.begin() + static_cast<std::ptrdiff_t>(at_ + n));
        at_ += n;
        return s;
    }

   private:
    const Bytes& b_;
    std::size_t at_ = 0;
};

}  // namespace

std::uint32_t djb2(const std::uint8_t* data, std::size_t size) {
    std::uint32_t h = 5381;
    for(std::size_t i = 0; i < size; i++) h = h * 33 + data[i];
    return h;
}

std::vector<FlashSection> parseFlashSections(const Bytes& flash) {
    if(flash.size() < kFlashPackageOffset + 2)
        throw std::runtime_error("the file is too short to be a dump of the camera's flash");
    if(flash[kFlashPackageOffset] != 'B' || flash[kFlashPackageOffset + 1] != 'R')
        throw std::runtime_error("no firmware package found 1 MiB into the file: is this a full dump of the flash, starting at address 0?");

    std::vector<FlashSection> sections;
    std::size_t at = kFlashPackageOffset + 2;
    while(sections.size() < kMaxSections && at + kEntrySize <= flash.size()) {
        std::string name;
        bool printable = true;
        for(std::size_t i = 0; i < 16; i++) {
            const std::uint8_t c = flash[at + i];
            if(c == 0) {
                // The rest of the field must be padding.
                for(std::size_t j = i; j < 16; j++) printable = printable && flash[at + j] == 0;
                break;
            }
            printable = printable && c >= 32 && c < 127;
            name.push_back(static_cast<char>(c));
        }
        if(!printable || name.empty()) break;  // end of the table
        FlashSection s;
        s.name = name;
        s.size = u32(flash, at + 16);
        s.offset = u32(flash, at + 20);
        s.checksum = u32(flash, at + 24);
        s.type = static_cast<std::uint16_t>(flash[at + 28] | flash[at + 29] << 8);
        const std::uint64_t end = static_cast<std::uint64_t>(kFlashPackageOffset) + s.offset + s.size;
        if(end > flash.size())
            throw std::runtime_error("section '" + s.name + "' runs past the end of the file: the dump is incomplete");
        sections.push_back(s);
        at += kEntrySize;
    }
    if(sections.empty()) throw std::runtime_error("the firmware package lists no sections");
    return sections;
}

std::vector<FlashAsset> parseAssetIndex(const Bytes& assets) {
    Reader r(assets);
    r.expect(0xb9, "structure");
    if(r.integer() != 1) throw std::runtime_error("the asset index is not laid out as expected (member count)");
    r.expect(0xbb, "map");
    const std::uint64_t count = r.integer();
    if(count > 64) throw std::runtime_error("the asset index lists an implausible number of assets");
    std::vector<FlashAsset> out;
    for(std::uint64_t i = 0; i < count; i++) {
        FlashAsset a;
        a.key = r.string();
        r.expect(0xb9, "asset entry");
        if(r.integer() != 3) throw std::runtime_error("the asset index is not laid out as expected (entry size)");
        a.offset = r.integer();
        a.size = r.integer();
        a.alignment = r.integer();
        out.push_back(a);
    }
    return out;
}

Extraction extractFromFlash(const Bytes& flash, const Inflate& inflate) {
    Extraction x;
    x.sections = parseFlashSections(flash);

    auto bytesOf = [&](const FlashSection& s) {
        const auto begin = flash.begin() + static_cast<std::ptrdiff_t>(kFlashPackageOffset + s.offset);
        return Bytes(begin, begin + s.size);
    };
    for(const auto& s : x.sections) {
        if(djb2(flash.data() + kFlashPackageOffset + s.offset, s.size) != s.checksum)
            throw std::runtime_error("section '" + s.name + "' does not match its checksum: the dump is damaged, read the flash again");
    }

    x.knownPackage = x.sections.size() == sizeof kKnown / sizeof kKnown[0];
    for(const auto& k : kKnown) {
        bool found = false;
        for(const auto& s : x.sections) found = found || (s.name == k.name && s.size == k.size && s.checksum == k.checksum);
        x.knownPackage = x.knownPackage && found;
    }

    const FlashSection fw = section(x.sections, "__firmware");
    Bytes firmware = inflate(flash.data() + kFlashPackageOffset + fw.offset, fw.size);
    if(firmware.empty()) throw std::runtime_error("the firmware section unpacked to nothing");

    const Bytes storage = bytesOf(section(x.sections, "asset_storage"));
    const auto index = parseAssetIndex(bytesOf(section(x.sections, "assets")));
    auto asset = [&](const std::string& what, bool (*matches)(const std::string&)) {
        for(const auto& a : index) {
            if(!matches(a.key)) continue;
            if(a.size == 0 || a.offset > storage.size() || a.size > storage.size() - a.offset)
                throw std::runtime_error("the " + what + " lies outside the asset storage");
            const auto begin = storage.begin() + static_cast<std::ptrdiff_t>(a.offset);
            return Bytes(begin, begin + static_cast<std::ptrdiff_t>(a.size));
        }
        throw std::runtime_error("the package on this flash holds no " + what);
    };
    Bytes tuning = asset("camera tuning", [](const std::string& k) { return k == "/pipeline/camTuning"; });
    // The network belongs to a numbered node of the shipped graph; the
    // number is the graph's business, the suffix is what names a network.
    Bytes network = asset("detection network", [](const std::string& k) {
        const std::string suffix = "/__blob";
        return k.size() > suffix.size() && k.compare(k.size() - suffix.size(), suffix.size(), suffix) == 0;
    });

    x.files.push_back({"firmware.mvcmd", std::move(firmware)});
    x.files.push_back({"camTuning.bin", std::move(tuning)});
    x.files.push_back({"detection.blob", std::move(network)});
    return x;
}

}  // namespace opalctl::core
