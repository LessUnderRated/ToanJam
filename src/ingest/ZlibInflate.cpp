#include "ingest/ZlibInflate.h"

#include <stdexcept>

extern "C"
{
#include <zlib.h>
}

namespace toanjam::ingest
{

std::vector<std::uint8_t> zlibInflate(std::span<const std::uint8_t> compressed)
{
    if (compressed.size() < 2)
        throw std::runtime_error("zlibInflate: input too small");

    z_stream stream {};
    stream.next_in = const_cast<Bytef*>(compressed.data());
    stream.avail_in = static_cast<uInt>(compressed.size());

    if (inflateInit(&stream) != Z_OK)
        throw std::runtime_error("zlibInflate: inflateInit failed");

    std::vector<std::uint8_t> output;
    output.reserve(compressed.size() * 4);

    std::uint8_t buffer[65536];
    int status = Z_OK;

    while (status == Z_OK)
    {
        stream.next_out = buffer;
        stream.avail_out = static_cast<uInt>(sizeof(buffer));
        status = inflate(&stream, Z_NO_FLUSH);

        if (status != Z_OK && status != Z_STREAM_END)
        {
            inflateEnd(&stream);
            throw std::runtime_error("zlibInflate: inflate failed");
        }

        const auto produced = sizeof(buffer) - stream.avail_out;
        output.insert(output.end(), buffer, buffer + produced);
    }

    inflateEnd(&stream);
    return output;
}

} // namespace toanjam::ingest
