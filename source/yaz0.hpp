#pragma once
#include <cstdint>
#include <vector>
#include <cstring>

namespace yaz0 {

inline bool is_yaz0(const std::vector<uint8_t>& data) {
    return data.size() >= 16 &&
           data[0] == 'Y' && data[1] == 'a' && data[2] == 'z' && data[3] == '0';
}

inline bool decompress(const std::vector<uint8_t>& src, std::vector<uint8_t>& dst) {
    if (!is_yaz0(src)) return false;

    uint32_t outSize = (uint32_t(src[4]) << 24) |
                       (uint32_t(src[5]) << 16) |
                       (uint32_t(src[6]) << 8)  |
                       uint32_t(src[7]);
    if (outSize == 0 || outSize > 64 * 1024 * 1024) return false;

    dst.assign(outSize, 0);
    size_t srcPos = 16;
    size_t dstPos = 0;
    uint32_t validBits = 0;
    uint8_t codeByte = 0;

    while (dstPos < outSize && srcPos < src.size()) {
        if (validBits == 0) {
            codeByte = src[srcPos++];
            validBits = 8;
        }
        if (codeByte & 0x80) {
            if (srcPos >= src.size()) return false;
            dst[dstPos++] = src[srcPos++];
        } else {
            if (srcPos + 1 >= src.size()) return false;
            uint8_t b1 = src[srcPos++];
            uint8_t b2 = src[srcPos++];
            uint32_t dist = ((uint32_t(b1 & 0x0F) << 8) | b2) + 1;
            if (dist > dstPos) return false;

            uint32_t len = (b1 >> 4);
            if (len == 0) {
                if (srcPos >= src.size()) return false;
                len = uint32_t(src[srcPos++]) + 0x12;
            } else {
                len += 2;
            }
            size_t copyPos = dstPos - dist;
            for (uint32_t i = 0; i < len && dstPos < outSize; ++i) {
                dst[dstPos++] = dst[copyPos++];
            }
        }
        codeByte <<= 1;
        --validBits;
    }
    return dstPos == outSize;
}

} // namespace yaz0
