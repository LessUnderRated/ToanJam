#include "ingest/WemToOgg.h"

#include "BinaryData.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace toanjam::ingest
{
namespace
{

constexpr int kOggHeaderBytes = 27;
constexpr int kOggMaxSegments = 255;
constexpr int kOggSegmentSize = 255;

int ilog(unsigned int value)
{
    int bits = 0;
    while (value != 0)
    {
        ++bits;
        value >>= 1;
    }
    return bits;
}

unsigned int codebookMapType1Quantvals(unsigned int entries, unsigned int dimensions)
{
    int bits = ilog(entries);
    auto vals = entries >> static_cast<unsigned int>(((bits - 1) * (static_cast<int>(dimensions) - 1)) / static_cast<int>(dimensions));

    while (true)
    {
        unsigned long acc = 1;
        unsigned long acc1 = 1;
        for (unsigned int i = 0; i < dimensions; ++i)
        {
            acc *= vals;
            acc1 *= vals + 1;
        }

        if (acc <= entries && acc1 > entries)
            return vals;

        if (acc > entries)
            --vals;
        else
            ++vals;
    }
}

std::uint16_t readU16LE(const std::uint8_t* p)
{
    return static_cast<std::uint16_t>(p[0] | (static_cast<std::uint16_t>(p[1]) << 8));
}

std::uint32_t readU32LE(const std::uint8_t* p)
{
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8)
         | (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}

void writeU32LE(char* dest, std::uint32_t value)
{
    dest[0] = static_cast<char>(value & 0xff);
    dest[1] = static_cast<char>((value >> 8) & 0xff);
    dest[2] = static_cast<char>((value >> 16) & 0xff);
    dest[3] = static_cast<char>((value >> 24) & 0xff);
}

std::uint32_t oggCrc(const char* data, int bytes)
{
    static const std::uint32_t table[256] = {
        0x00000000, 0x04c11db7, 0x09823b6e, 0x0d4326d9, 0x130476dc, 0x17c56b6b, 0x1a864db2, 0x1e475005,
        0x2608edb8, 0x22c9f00f, 0x2f8ad6d6, 0x2b4bcb61, 0x350c9b64, 0x31cd86d3, 0x3c8ea00a, 0x384fbdbd,
        0x4c11db70, 0x48d0c6c7, 0x4593e01e, 0x4152fda9, 0x5f15adac, 0x5bd4b01b, 0x569796c2, 0x52568b75,
        0x6a1936c8, 0x6ed82b7f, 0x639b0da6, 0x675a1011, 0x791d4014, 0x7ddc5da3, 0x709f7b7a, 0x745e66cd,
        0x9823b6e0, 0x9ce2ab57, 0x91a18d8e, 0x95609039, 0x8b27c03c, 0x8fe6dd8b, 0x82a5fb52, 0x8664e6e5,
        0xbe2b5b58, 0xbaea46ef, 0xb7a96036, 0xb3687d81, 0xad2f2d84, 0xa9ee3033, 0xa4ad16ea, 0xa06c0b5d,
        0xd4326d90, 0xd0f37027, 0xddb056fe, 0xd9714b49, 0xc7361b4c, 0xc3f706fb, 0xceb42022, 0xca753d95,
        0xf23a8028, 0xf6fb9d9f, 0xfbb8bb46, 0xff79a6f1, 0xe13ef6f4, 0xe5ffeb43, 0xe8bccd9a, 0xec7dd02d,
        0x34867077, 0x30476dc0, 0x3d044b19, 0x39c556ae, 0x278206ab, 0x23431b1c, 0x2e003dc5, 0x2ac12072,
        0x128e9dcf, 0x164f8078, 0x1b0ca6a1, 0x1fcdbb16, 0x018aeb13, 0x054bf6a4, 0x0808d07d, 0x0cc9cdca,
        0x7897ab07, 0x7c56b6b0, 0x71159069, 0x75d48dde, 0x6b93dddb, 0x6f52c06c, 0x6211e6b5, 0x66d0fb02,
        0x5e9f46bf, 0x5a5e5b08, 0x571d7dd1, 0x53dc6066, 0x4d9b3063, 0x495a2dd4, 0x44190b0d, 0x40d816ba,
        0xaca5c697, 0xa864db20, 0xa527fdf9, 0xa1e6e04e, 0xbfa1b04b, 0xbb60adfc, 0xb6238b25, 0xb2e29692,
        0x8aad2b2f, 0x8e6c3698, 0x832f1041, 0x87ee0df6, 0x99a95df3, 0x9d684044, 0x902b669d, 0x94ea7b2a,
        0xe0b41de7, 0xe4750050, 0xe9362689, 0xedf73b3e, 0xf3b06b3b, 0xf771768c, 0xfa325055, 0xfef34de2,
        0xc6bcf05f, 0xc27dede8, 0xcf3ecb31, 0xcbffd686, 0xd5b88683, 0xd1799b34, 0xdc3abded, 0xd8fba05a,
        0x690ce0ee, 0x6dcdfd59, 0x608edb80, 0x644fc637, 0x7a089632, 0x7ec98b85, 0x738aad5c, 0x774bb0eb,
        0x4f040d56, 0x4bc510e1, 0x46863638, 0x42472b8f, 0x5c007b8a, 0x58c1663d, 0x558240e4, 0x51435d53,
        0x251d3b9e, 0x21dc2629, 0x2c9f00f0, 0x285e1d47, 0x36194d42, 0x32d850f5, 0x3f9b762c, 0x3b5a6b9b,
        0x0315d626, 0x07d4cb91, 0x0a97ed48, 0x0e56f0ff, 0x1011a0fa, 0x14d0bd4d, 0x19939b94, 0x1d528623,
        0xf12f560e, 0xf5ee4bb9, 0xf8ad6d60, 0xfc6c70d7, 0xe22b20d2, 0xe6ea3d65, 0xeba91bbc, 0xef68060b,
        0xd727bbb6, 0xd3e6a601, 0xdea580d8, 0xda649d6f, 0xc423cd6a, 0xc0e2d0dd, 0xcda1f604, 0xc960ebb3,
        0xbd3e8d7e, 0xb9ff90c9, 0xb4bcb610, 0xb07daba7, 0xae3afba2, 0xaafbe615, 0xa7b8c0cc, 0xa379dd7b,
        0x9b3660c6, 0x9ff77d71, 0x92b45ba8, 0x9675461f, 0x8832161a, 0x8cf30bad, 0x81b02d74, 0x857130c3,
        0x5d8a9099, 0x594b8d2e, 0x5408abf7, 0x50c9b640, 0x4e8ee645, 0x4a4ffbf2, 0x470cdd2b, 0x43cdc09c,
        0x7b827d21, 0x7f436096, 0x7200464f, 0x76c15bf8, 0x68860bfd, 0x6c47164a, 0x61043093, 0x65c52d24,
        0x119b4be9, 0x155a565e, 0x18197087, 0x1cd86d30, 0x029f3d35, 0x065e2082, 0x0b1d065b, 0x0fdc1bec,
        0x3793a651, 0x3352bbe6, 0x3e119d3f, 0x3ad08088, 0x2497d08d, 0x2056cd3a, 0x2d15ebe3, 0x29d4f654,
        0xc5a92679, 0xc1683bce, 0xcc2b1d17, 0xc8ea00a0, 0xd6ad50a5, 0xd26c4d12, 0xdf2f6bcb, 0xdbee767c,
        0xe3a1cbc1, 0xe760d676, 0xea23f0af, 0xeee2ed18, 0xf0a5bd1d, 0xf464a0aa, 0xf9278673, 0xfde69bc4,
        0x89b8fd09, 0x8d79e0be, 0x803ac667, 0x84fbdbd0, 0x9abc8bd5, 0x9e7d9662, 0x933eb0bb, 0x97ffad0c,
        0xafb010b1, 0xab710d06, 0xa6322bdf, 0xa2f33668, 0xbcb4666d, 0xb8757bda, 0xb5365d03, 0xb1f740b4
    };

    std::uint32_t crc = 0;
    for (int i = 0; i < bytes; ++i)
        crc = (crc << 8) ^ table[((crc >> 24) & 0xff) ^ static_cast<unsigned char>(data[i])];
    return crc;
}

class BitReader
{
public:
    BitReader(const std::uint8_t* data, std::size_t size)
        : data_(data), size_(size)
    {
    }

    bool getBit()
    {
        if (bitsLeft_ == 0)
        {
            if (byteIndex_ >= size_)
                throw std::runtime_error("WEM bitstream truncated");
            buffer_ = data_[byteIndex_++];
            bitsLeft_ = 8;
        }

        --bitsLeft_;
        return (buffer_ & static_cast<std::uint8_t>(0x80 >> bitsLeft_)) != 0;
    }

    std::uint32_t getBits(int count)
    {
        std::uint32_t value = 0;
        for (int i = 0; i < count; ++i)
        {
            if (getBit())
                value |= (1u << i);
        }
        return value;
    }

    std::uint8_t peekByte(std::size_t offsetFromStart) const
    {
        if (offsetFromStart >= size_)
            throw std::runtime_error("WEM bitstream truncated");
        return data_[offsetFromStart];
    }

    std::size_t size() const { return size_; }

private:
    const std::uint8_t* data_ = nullptr;
    std::size_t size_ = 0;
    std::size_t byteIndex_ = 0;
    int bitsLeft_ = 0;
    std::uint8_t buffer_ = 0;
};

class OggWriter
{
public:
    explicit OggWriter(std::vector<std::uint8_t>& output)
        : output_(output)
    {
        page_.assign(kOggHeaderBytes + kOggMaxSegments + kOggSegmentSize * kOggMaxSegments, 0);
    }

    void putBit(bool bit)
    {
        if (bit)
            bitBuffer_ = static_cast<char>(bitBuffer_ | (1 << bitsStored_));
        ++bitsStored_;
        if (bitsStored_ == 8)
            flushBits();
    }

    void putBits(std::uint32_t value, int count)
    {
        for (int i = 0; i < count; ++i)
            putBit((value & (1u << i)) != 0);
    }

    void flushBits()
    {
        if (bitsStored_ == 0)
            return;

        if (pageBytes_ >= kOggSegmentSize * kOggMaxSegments)
            throw std::runtime_error("Ogg packet overflow");

        page_[static_cast<std::size_t>(kOggHeaderBytes + kOggMaxSegments + pageBytes_)] = bitBuffer_;
        ++pageBytes_;
        bitsStored_ = 0;
        bitBuffer_ = 0;
    }

    void setGranule(std::uint32_t granule) { granule_ = granule; }

    void flushPage(bool continued = false, bool last = false)
    {
        if (pageBytes_ != kOggSegmentSize * kOggMaxSegments)
            flushBits();

        if (pageBytes_ == 0)
            return;

        unsigned int segments = static_cast<unsigned int>((pageBytes_ + kOggSegmentSize) / kOggSegmentSize);
        if (segments == kOggMaxSegments + 1)
            segments = kOggMaxSegments;

        for (int i = 0; i < pageBytes_; ++i)
            page_[static_cast<std::size_t>(kOggHeaderBytes + static_cast<int>(segments) + i)] =
                page_[static_cast<std::size_t>(kOggHeaderBytes + kOggMaxSegments + i)];

        page_[0] = 'O';
        page_[1] = 'g';
        page_[2] = 'g';
        page_[3] = 'S';
        page_[4] = 0;
        page_[5] = static_cast<char>((continued_ ? 1 : 0) | (first_ ? 2 : 0) | (last ? 4 : 0));
        writeU32LE(&page_[6], granule_);
        writeU32LE(&page_[10], granule_ == 0xffffffffu ? 0xffffffffu : 0);
        writeU32LE(&page_[14], 1);
        writeU32LE(&page_[18], seqno_);
        writeU32LE(&page_[22], 0);
        page_[26] = static_cast<char>(segments);

        auto bytesLeft = static_cast<unsigned int>(pageBytes_);
        for (unsigned int i = 0; i < segments; ++i)
        {
            if (bytesLeft >= kOggSegmentSize)
            {
                bytesLeft -= kOggSegmentSize;
                page_[27 + i] = static_cast<char>(kOggSegmentSize);
            }
            else
            {
                page_[27 + i] = static_cast<char>(bytesLeft);
            }
        }

        const auto total = kOggHeaderBytes + static_cast<int>(segments) + pageBytes_;
        writeU32LE(&page_[22], oggCrc(page_.data(), total));
        output_.insert(output_.end(), page_.begin(), page_.begin() + total);

        ++seqno_;
        first_ = false;
        continued_ = continued;
        pageBytes_ = 0;
    }

private:
    std::vector<std::uint8_t>& output_;
    std::vector<char> page_;
    char bitBuffer_ = 0;
    int bitsStored_ = 0;
    int pageBytes_ = 0;
    bool first_ = true;
    bool continued_ = false;
    std::uint32_t granule_ = 0;
    std::uint32_t seqno_ = 0;
};

void writeVorbisPacketHeader(OggWriter& os, std::uint8_t type)
{
    static constexpr char kVorbis[6] = { 'v', 'o', 'r', 'b', 'i', 's' };
    os.putBits(type, 8);
    for (char c : kVorbis)
        os.putBits(static_cast<std::uint8_t>(c), 8);
}

class PackedCodebooks
{
public:
    PackedCodebooks()
    {
        const auto* raw = reinterpret_cast<const std::uint8_t*>(BinaryData::packed_codebooks_aoTuV_603_bin);
        const auto size = static_cast<std::size_t>(BinaryData::packed_codebooks_aoTuV_603_binSize);
        const auto offsetTable = readU32LE(raw + size - 4);
        if (offsetTable >= size)
            throw std::runtime_error("Packed codebook table is corrupt");

        count_ = (size - offsetTable) / 4;
        data_.assign(raw, raw + offsetTable);
        offsets_.resize(count_);
        for (std::size_t i = 0; i < count_; ++i)
            offsets_[i] = readU32LE(raw + offsetTable + i * 4);
    }

    void rebuild(int id, OggWriter& os) const
    {
        if (id < 0 || static_cast<std::size_t>(id) + 1 >= count_)
            throw std::runtime_error("Unknown Vorbis codebook id in WEM");

        const auto start = offsets_[static_cast<std::size_t>(id)];
        const auto end = offsets_[static_cast<std::size_t>(id) + 1];
        if (end < start || end > data_.size())
            throw std::runtime_error("Vorbis codebook bounds are invalid");

        BitReader bits(data_.data() + start, end - start);
        const auto dimensions = bits.getBits(4);
        const auto entries = bits.getBits(14);
        os.putBits(0x564342, 24);
        os.putBits(dimensions, 16);
        os.putBits(entries, 24);

        const auto ordered = bits.getBits(1);
        os.putBits(ordered, 1);
        if (ordered != 0)
        {
            const auto initialLength = bits.getBits(5);
            os.putBits(initialLength, 5);
            unsigned int currentEntry = 0;
            while (currentEntry < entries)
            {
                const auto number = bits.getBits(ilog(entries - currentEntry));
                os.putBits(number, ilog(entries - currentEntry));
                currentEntry += number;
            }
            if (currentEntry > entries)
                throw std::runtime_error("Vorbis codebook entry overflow");
        }
        else
        {
            const auto codewordLengthLength = bits.getBits(3);
            const auto sparse = bits.getBits(1);
            if (codewordLengthLength == 0 || codewordLengthLength > 5)
                throw std::runtime_error("Invalid Vorbis codebook length");

            os.putBits(sparse, 1);
            for (unsigned int i = 0; i < entries; ++i)
            {
                bool present = true;
                if (sparse != 0)
                {
                    const auto flag = bits.getBits(1);
                    os.putBits(flag, 1);
                    present = flag != 0;
                }
                if (present)
                    os.putBits(bits.getBits(static_cast<int>(codewordLengthLength)), 5);
            }
        }

        const auto lookupType = bits.getBits(1);
        os.putBits(lookupType, 4);
        if (lookupType == 1)
        {
            os.putBits(bits.getBits(32), 32);
            os.putBits(bits.getBits(32), 32);
            const auto valueLength = bits.getBits(4);
            os.putBits(valueLength, 4);
            os.putBits(bits.getBits(1), 1);
            const auto quantvals = codebookMapType1Quantvals(entries, dimensions);
            for (unsigned int i = 0; i < quantvals; ++i)
                os.putBits(bits.getBits(static_cast<int>(valueLength + 1)), static_cast<int>(valueLength + 1));
        }
        else if (lookupType != 0)
        {
            throw std::runtime_error("Unsupported Vorbis codebook lookup");
        }
    }

private:
    std::vector<std::uint8_t> data_;
    std::vector<std::uint32_t> offsets_;
    std::size_t count_ = 0;
};

struct Packet
{
    std::size_t headerSize = 0;
    std::size_t payloadOffset = 0;
    std::size_t nextOffset = 0;
    std::uint16_t size = 0;
    std::uint32_t granule = 0;
};

Packet readPacket(std::span<const std::uint8_t> bytes, std::size_t offset, bool noGranule)
{
    Packet packet;
    packet.headerSize = noGranule ? 2 : 6;
    if (offset + packet.headerSize > bytes.size())
        throw std::runtime_error("WEM packet header truncated");

    packet.size = readU16LE(bytes.data() + offset);
    packet.granule = noGranule ? 0 : readU32LE(bytes.data() + offset + 2);
    packet.payloadOffset = offset + packet.headerSize;
    packet.nextOffset = packet.payloadOffset + packet.size;
    return packet;
}

struct WemInfo
{
    std::uint16_t channels = 0;
    std::uint32_t sampleRate = 0;
    std::uint32_t avgBytesPerSecond = 0;
    std::uint8_t blocksize0 = 0;
    std::uint8_t blocksize1 = 0;
    std::size_t dataOffset = 0;
    std::size_t dataSize = 0;
    std::uint32_t setupPacketOffset = 0;
    std::uint32_t firstAudioPacketOffset = 0;
    bool noGranule = false;
    bool modPackets = false;
};

WemInfo parseWem(std::span<const std::uint8_t> bytes)
{
    if (bytes.size() < 16)
        throw std::runtime_error("WEM is too small");
    if (std::memcmp(bytes.data(), "RIFF", 4) != 0)
        throw std::runtime_error("WEM is not little-endian RIFF");
    if (std::memcmp(bytes.data() + 8, "WAVE", 4) != 0)
        throw std::runtime_error("WEM is missing WAVE header");

    std::int64_t fmtOffset = -1;
    std::uint32_t fmtSize = 0;
    std::int64_t vorbOffset = -1;
    std::int32_t vorbSize = -1;
    std::int64_t dataOffset = -1;
    std::uint32_t dataSize = 0;

    const auto riffSize = static_cast<std::size_t>(readU32LE(bytes.data() + 4) + 8);
    std::size_t chunkOffset = 12;
    while (chunkOffset + 8 <= std::min(riffSize, bytes.size()))
    {
        const auto type = bytes.data() + chunkOffset;
        const auto chunkSize = readU32LE(bytes.data() + chunkOffset + 4);
        const auto payload = chunkOffset + 8;

        if (std::memcmp(type, "fmt ", 4) == 0)
        {
            fmtOffset = static_cast<std::int64_t>(payload);
            fmtSize = chunkSize;
        }
        else if (std::memcmp(type, "vorb", 4) == 0)
        {
            vorbOffset = static_cast<std::int64_t>(payload);
            vorbSize = static_cast<std::int32_t>(chunkSize);
        }
        else if (std::memcmp(type, "data", 4) == 0)
        {
            dataOffset = static_cast<std::int64_t>(payload);
            dataSize = chunkSize;
        }

        chunkOffset = payload + chunkSize;
    }

    if (fmtOffset < 0 || dataOffset < 0)
        throw std::runtime_error("WEM is missing fmt/data chunks");
    if (vorbOffset < 0)
    {
        if (fmtSize != 0x42)
            throw std::runtime_error("Unsupported WEM fmt size");
        vorbOffset = fmtOffset + 0x18;
    }

    const auto* fmt = bytes.data() + static_cast<std::size_t>(fmtOffset);
    if (readU16LE(fmt) != 0xffff)
        throw std::runtime_error("WEM is not Wwise Vorbis");

    WemInfo info;
    info.channels = readU16LE(fmt + 2);
    info.sampleRate = readU32LE(fmt + 4);
    info.avgBytesPerSecond = readU32LE(fmt + 8);
    info.dataOffset = static_cast<std::size_t>(dataOffset);
    info.dataSize = dataSize;

    const auto* vorb = bytes.data() + static_cast<std::size_t>(vorbOffset);
    info.noGranule = (vorbSize < 0 || vorbSize == 0x2A);
    if (info.noGranule)
    {
        const auto modSignal = readU32LE(vorb + 4);
        if (modSignal != 0x4A && modSignal != 0x4B && modSignal != 0x69 && modSignal != 0x70)
            info.modPackets = true;
        info.setupPacketOffset = readU32LE(vorb + 0x10);
        info.firstAudioPacketOffset = readU32LE(vorb + 0x14);
        info.blocksize0 = vorb[0x28];
        info.blocksize1 = vorb[0x29];
    }
    else
    {
        info.setupPacketOffset = readU32LE(vorb + 0x18);
        info.firstAudioPacketOffset = readU32LE(vorb + 0x1C);
        if (vorbSize == 0x32 || vorbSize == 0x34)
        {
            info.blocksize0 = vorb[0x30];
            info.blocksize1 = vorb[0x31];
        }
        else
        {
            throw std::runtime_error("WEM uses an old header triad that is not converted yet");
        }
    }

    return info;
}

void generateIdentification(OggWriter& os, const WemInfo& info)
{
    writeVorbisPacketHeader(os, 1);
    os.putBits(0, 32);
    os.putBits(info.channels, 8);
    os.putBits(info.sampleRate, 32);
    os.putBits(0, 32);
    os.putBits(info.avgBytesPerSecond * 8, 32);
    os.putBits(0, 32);
    os.putBits(info.blocksize0, 4);
    os.putBits(info.blocksize1, 4);
    os.putBits(1, 1);
    os.flushPage();
}

void generateComment(OggWriter& os)
{
    static constexpr char kVendor[] = "ToanJam Wwise-to-Ogg";
    writeVorbisPacketHeader(os, 3);
    os.putBits(static_cast<std::uint32_t>(sizeof(kVendor) - 1), 32);
    for (std::size_t i = 0; i < sizeof(kVendor) - 1; ++i)
        os.putBits(static_cast<std::uint8_t>(kVendor[i]), 8);
    os.putBits(0, 32);
    os.putBits(1, 1);
    os.flushPage();
}

void generateSetup(OggWriter& os, std::span<const std::uint8_t> bytes, const WemInfo& info,
                   const PackedCodebooks& codebooks, std::vector<bool>& modeBlockflag, int& modeBits)
{
    writeVorbisPacketHeader(os, 5);

    const auto setup = readPacket(bytes, info.dataOffset + info.setupPacketOffset, info.noGranule);
    BitReader is(bytes.data() + setup.payloadOffset, setup.size);

    const auto codebookCountLess1 = is.getBits(8);
    const auto codebookCount = codebookCountLess1 + 1;
    os.putBits(codebookCountLess1, 8);
    for (unsigned int i = 0; i < codebookCount; ++i)
        codebooks.rebuild(static_cast<int>(is.getBits(10)), os);

    os.putBits(0, 6);
    os.putBits(0, 16);

    const auto floorCountLess1 = is.getBits(6);
    const auto floorCount = floorCountLess1 + 1;
    os.putBits(floorCountLess1, 6);

    for (unsigned int i = 0; i < floorCount; ++i)
    {
        os.putBits(1, 16);
        const auto partitions = is.getBits(5);
        os.putBits(partitions, 5);

        std::vector<unsigned int> partitionClass(partitions);
        unsigned int maximumClass = 0;
        for (unsigned int j = 0; j < partitions; ++j)
        {
            partitionClass[j] = is.getBits(4);
            os.putBits(partitionClass[j], 4);
            maximumClass = std::max(maximumClass, partitionClass[j]);
        }

        std::vector<unsigned int> classDimensions(maximumClass + 1);
        for (unsigned int j = 0; j <= maximumClass; ++j)
        {
            const auto dimensionsLess1 = is.getBits(3);
            os.putBits(dimensionsLess1, 3);
            classDimensions[j] = dimensionsLess1 + 1;
            const auto subclasses = is.getBits(2);
            os.putBits(subclasses, 2);
            if (subclasses != 0)
                os.putBits(is.getBits(8), 8);
            for (unsigned int k = 0; k < (1u << subclasses); ++k)
                os.putBits(is.getBits(8), 8);
        }

        os.putBits(is.getBits(2), 2);
        const auto rangebits = is.getBits(4);
        os.putBits(rangebits, 4);
        for (unsigned int j = 0; j < partitions; ++j)
        {
            for (unsigned int k = 0; k < classDimensions[partitionClass[j]]; ++k)
                os.putBits(is.getBits(static_cast<int>(rangebits)), static_cast<int>(rangebits));
        }
    }

    const auto residueCountLess1 = is.getBits(6);
    const auto residueCount = residueCountLess1 + 1;
    os.putBits(residueCountLess1, 6);
    for (unsigned int i = 0; i < residueCount; ++i)
    {
        const auto residueType = is.getBits(2);
        os.putBits(residueType, 16);
        os.putBits(is.getBits(24), 24);
        os.putBits(is.getBits(24), 24);
        os.putBits(is.getBits(24), 24);
        const auto classificationsLess1 = is.getBits(6);
        os.putBits(classificationsLess1, 6);
        os.putBits(is.getBits(8), 8);
        const auto classifications = classificationsLess1 + 1;

        std::vector<unsigned int> cascade(classifications);
        for (unsigned int j = 0; j < classifications; ++j)
        {
            const auto lowBits = is.getBits(3);
            os.putBits(lowBits, 3);
            const auto bitflag = is.getBits(1);
            os.putBits(bitflag, 1);
            unsigned int highBits = 0;
            if (bitflag != 0)
            {
                highBits = is.getBits(5);
                os.putBits(highBits, 5);
            }
            cascade[j] = highBits * 8 + lowBits;
        }

        for (unsigned int j = 0; j < classifications; ++j)
        {
            for (int k = 0; k < 8; ++k)
            {
                if ((cascade[j] & (1u << k)) != 0)
                    os.putBits(is.getBits(8), 8);
            }
        }
    }

    const auto mappingCountLess1 = is.getBits(6);
    const auto mappingCount = mappingCountLess1 + 1;
    os.putBits(mappingCountLess1, 6);
    for (unsigned int i = 0; i < mappingCount; ++i)
    {
        os.putBits(0, 16);
        const auto submapsFlag = is.getBits(1);
        os.putBits(submapsFlag, 1);
        unsigned int submaps = 1;
        if (submapsFlag != 0)
        {
            const auto submapsLess1 = is.getBits(4);
            submaps = submapsLess1 + 1;
            os.putBits(submapsLess1, 4);
        }

        const auto squarePolar = is.getBits(1);
        os.putBits(squarePolar, 1);
        if (squarePolar != 0)
        {
            const auto couplingLess1 = is.getBits(8);
            os.putBits(couplingLess1, 8);
            const auto couplingSteps = couplingLess1 + 1;
            const auto channelBits = ilog(info.channels - 1);
            for (unsigned int j = 0; j < couplingSteps; ++j)
            {
                os.putBits(is.getBits(channelBits), channelBits);
                os.putBits(is.getBits(channelBits), channelBits);
            }
        }

        os.putBits(is.getBits(2), 2);
        if (submaps > 1)
        {
            for (unsigned int j = 0; j < info.channels; ++j)
                os.putBits(is.getBits(4), 4);
        }

        for (unsigned int j = 0; j < submaps; ++j)
        {
            os.putBits(is.getBits(8), 8);
            os.putBits(is.getBits(8), 8);
            os.putBits(is.getBits(8), 8);
        }
    }

    const auto modeCountLess1 = is.getBits(6);
    const auto modeCount = modeCountLess1 + 1;
    os.putBits(modeCountLess1, 6);
    modeBlockflag.assign(modeCount, false);
    modeBits = ilog(modeCount - 1);
    for (unsigned int i = 0; i < modeCount; ++i)
    {
        const auto blockFlag = is.getBits(1);
        os.putBits(blockFlag, 1);
        modeBlockflag[i] = blockFlag != 0;
        os.putBits(0, 16);
        os.putBits(0, 16);
        os.putBits(is.getBits(8), 8);
    }

    os.putBits(1, 1);
    os.flushPage();
}

unsigned int readPacketMode(std::span<const std::uint8_t> bytes, const Packet& packet,
                            const WemInfo& info, int modeBits)
{
    if (packet.size == 0)
        return 0;

    BitReader bits(bytes.data() + packet.payloadOffset, packet.size);
    if (!info.modPackets)
        bits.getBits(1);
    return bits.getBits(modeBits);
}

int blockSizeForMode(unsigned int mode, const WemInfo& info, const std::vector<bool>& modeBlockflag)
{
    const auto longBlock = mode < modeBlockflag.size() && modeBlockflag[mode];
    const auto power = longBlock ? info.blocksize1 : info.blocksize0;
    return 1 << power;
}

void generateAudio(OggWriter& os, std::span<const std::uint8_t> bytes, const WemInfo& info,
                   const std::vector<bool>& modeBlockflag, int modeBits)
{
    auto offset = info.dataOffset + info.firstAudioPacketOffset;
    const auto dataEnd = info.dataOffset + info.dataSize;
    bool prevBlockflag = false;
    int prevBlocksize = 0;
    std::uint32_t granule = 0;

    while (offset < dataEnd)
    {
        const auto packet = readPacket(bytes, offset, info.noGranule);
        if (packet.payloadOffset + packet.size > bytes.size())
            break;

        const auto modeNumber = readPacketMode(bytes, packet, info, modeBits);
        const auto blocksize = blockSizeForMode(modeNumber, info, modeBlockflag);
        if (prevBlocksize != 0)
            granule += static_cast<std::uint32_t>((prevBlocksize + blocksize) / 4);
        prevBlocksize = blocksize;

        if (info.noGranule || packet.granule == 0 || packet.granule == 0xffffffffu)
            os.setGranule(granule == 0 ? 1 : granule);
        else
            os.setGranule(packet.granule);

        if (info.modPackets)
        {
            if (modeBlockflag.empty())
                throw std::runtime_error("WEM mode flags were not loaded");

            BitReader firstByte(bytes.data() + packet.payloadOffset, packet.size);
            os.putBits(0, 1);
            const auto writtenMode = firstByte.getBits(modeBits);
            os.putBits(writtenMode, modeBits);

            if (writtenMode >= modeBlockflag.size())
                throw std::runtime_error("WEM mode number out of range");

            if (modeBlockflag[writtenMode])
            {
                bool nextBlockflag = false;
                if (packet.nextOffset + 2 <= dataEnd)
                {
                    const auto next = readPacket(bytes, packet.nextOffset, info.noGranule);
                    if (next.size > 0 && next.payloadOffset < bytes.size())
                    {
                        const auto nextMode = readPacketMode(bytes, next, info, modeBits);
                        if (nextMode < modeBlockflag.size())
                            nextBlockflag = modeBlockflag[nextMode];
                    }
                }

                os.putBits(prevBlockflag ? 1u : 0u, 1);
                os.putBits(nextBlockflag ? 1u : 0u, 1);
            }

            prevBlockflag = modeBlockflag[writtenMode];
            os.putBits(firstByte.getBits(8 - modeBits), 8 - modeBits);

            for (std::uint16_t i = 1; i < packet.size; ++i)
                os.putBits(bytes[packet.payloadOffset + i], 8);
        }
        else
        {
            for (std::uint16_t i = 0; i < packet.size; ++i)
                os.putBits(bytes[packet.payloadOffset + i], 8);
        }

        offset = packet.nextOffset;
        os.flushPage(false, offset >= dataEnd);
    }
}

} // namespace

WemConvertResult convertWemToOgg(std::span<const std::uint8_t> wemBytes)
{
    WemConvertResult result;
    try
    {
        const auto info = parseWem(wemBytes);
        PackedCodebooks codebooks;
        OggWriter writer(result.ogg);
        generateIdentification(writer, info);
        generateComment(writer);
        std::vector<bool> modeBlockflag;
        int modeBits = 0;
        generateSetup(writer, wemBytes, info, codebooks, modeBlockflag, modeBits);
        generateAudio(writer, wemBytes, info, modeBlockflag, modeBits);
        if (result.ogg.size() < 64)
            throw std::runtime_error("Converted Ogg was empty");
    }
    catch (const std::exception& ex)
    {
        result.ogg.clear();
        result.error = ex.what();
    }

    return result;
}

} // namespace toanjam::ingest
