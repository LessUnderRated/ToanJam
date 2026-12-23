#include "ingest/ZlibInflate.h"

#include <algorithm>
#include <stdexcept>

extern "C"
{
#include <zlib.h>
}

namespace toanjam::ingest
{

std::vector<std::uint8_t> zlibInflate(std::span<const std::uint8_t> compressed, std::size_t sizeHint)
{
    z_stream stream {};
    stream.next_in = const_cast<Bytef*>(compressed.data());
    stream.avail_in = static_cast<uInt>(compressed.size());
    if (inflateInit(&stream) != Z_OK)
        throw std::runtime_error("Could not start zlib");

    constexpr std::size_t kMinChunk = 65536;
    std::vector<std::uint8_t> output(std::max(sizeHint, kMinChunk));
    std::size_t written = 0;
    auto status = Z_OK;
    while (status == Z_OK)
    {
        if (written == output.size())
            output.resize(output.size() * 2);
        const auto space = std::min<std::size_t>(output.size() - written, 0x40000000);
        stream.next_out = output.data() + written;
        stream.avail_out = static_cast<uInt>(space);
        status = inflate(&stream, Z_NO_FLUSH);
        written += space - stream.avail_out;
    }
    inflateEnd(&stream);

    if (status != Z_STREAM_END)
        throw std::runtime_error("Damaged compressed data");
    output.resize(written);
    return output;
}

} // namespace toanjam::ingest
