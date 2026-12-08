// Reading a flash dump, inflating the firmware and writing the three files.
// zlib lives here and nowhere else.

#include <cerrno>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <stdexcept>

#include <zlib.h>

#include "opalctl/adapters/adapters.hpp"

namespace opalctl::adapters {

core::Bytes readWholeFile(const std::string& path) {
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if(!in) throw std::runtime_error("cannot open " + path + ": " + std::strerror(errno));
    const auto size = in.tellg();
    // A flash dump is 16 or 32 MB; anything far larger is not one.
    if(size < 0 || size > (256ll << 20)) throw std::runtime_error(path + " is not the size of a flash dump");
    core::Bytes data(static_cast<std::size_t>(size));
    in.seekg(0);
    in.read(reinterpret_cast<char*>(data.data()), size);
    if(!in) throw std::runtime_error("cannot read " + path);
    return data;
}

core::Bytes inflateZlib(const std::uint8_t* data, std::size_t size) {
    z_stream z{};
    if(inflateInit(&z) != Z_OK) throw std::runtime_error("zlib would not start");
    z.next_in = const_cast<Bytef*>(data);
    z.avail_in = static_cast<uInt>(size);
    core::Bytes out;
    std::vector<std::uint8_t> chunk(1 << 20);
    int rc = Z_OK;
    while(rc == Z_OK) {
        z.next_out = chunk.data();
        z.avail_out = static_cast<uInt>(chunk.size());
        rc = inflate(&z, Z_NO_FLUSH);
        out.insert(out.end(), chunk.begin(), chunk.begin() + static_cast<std::ptrdiff_t>(chunk.size() - z.avail_out));
        // A firmware image is about 25 MB; refuse to fill the disk.
        if(out.size() > (512u << 20)) rc = Z_MEM_ERROR;
    }
    inflateEnd(&z);
    // Z_STREAM_END also means zlib checked the stream's own checksum.
    if(rc != Z_STREAM_END) throw std::runtime_error("the firmware section does not unpack: the dump is damaged");
    return out;
}

void writeNewFile(const std::string& path, const core::Bytes& data, bool overwrite) {
    namespace fs = std::filesystem;
    if(!overwrite && fs::exists(path)) throw std::runtime_error(path + " already exists (give --force to replace it)");
    fs::create_directories(fs::path(path).parent_path());
    // Written beside the target and renamed, so that a file with the right
    // name is never a partial one.
    const std::string partial = path + ".partial";
    {
        std::ofstream out(partial, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
        out.flush();
        if(!out) {
            std::error_code ignored;
            fs::remove(partial, ignored);
            throw std::runtime_error("cannot write " + path + ": " + std::strerror(errno));
        }
    }
    fs::rename(partial, path);
}

}  // namespace opalctl::adapters
