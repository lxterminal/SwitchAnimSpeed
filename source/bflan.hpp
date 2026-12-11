#pragma once
#include <cstdint>
#include <vector>
#include <cstring>
#include <cmath>
#include <algorithm>

namespace bflan {

inline uint16_t rd16(const uint8_t* p) {
    return uint16_t(p[0] | (p[1] << 8));
}
inline uint32_t rd32(const uint8_t* p) {
    return uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
inline float rdf32(const uint8_t* p) {
    uint32_t u = rd32(p);
    float f = 0.0f;
    std::memcpy(&f, &u, sizeof(float));
    return f;
}
inline void wr16(uint8_t* p, uint16_t v) {
    p[0] = uint8_t(v & 0xFF);
    p[1] = uint8_t((v >> 8) & 0xFF);
}
inline void wr32(uint8_t* p, uint32_t v) {
    p[0] = uint8_t(v & 0xFF);
    p[1] = uint8_t((v >> 8) & 0xFF);
    p[2] = uint8_t((v >> 16) & 0xFF);
    p[3] = uint8_t((v >> 24) & 0xFF);
}
inline void wrf32(uint8_t* p, float f) {
    uint32_t u = 0;
    std::memcpy(&u, &f, sizeof(uint32_t));
    wr32(p, u);
}

// Scales all animation timing in a Switch BFLAN (Little Endian FLAN) by `speed` (e.g. 2.0f = 2x faster).
// Returns true if the BFLAN was a multi-frame animation and got modified.
inline bool scale_animation_speed(std::vector<uint8_t>& buf, float speed) {
    if (speed <= 0.05f || std::fabs(speed - 1.0f) < 0.001f) return false;
    if (buf.size() < 0x20 || std::memcmp(buf.data(), "FLAN", 4) != 0) return false;
    if (!(buf[4] == 0xFF && buf[5] == 0xFE)) return false; // Little Endian Switch BFLAN

    uint16_t headerSize = rd16(buf.data() + 6);
    uint16_t sectionCount = rd16(buf.data() + 16);
    float timeScale = 1.0f / speed;

    size_t secOff = headerSize;
    for (uint16_t s = 0; s < sectionCount; ++s) {
        if (secOff + 8 > buf.size()) break;
        uint32_t secSize = rd32(buf.data() + secOff + 4);
        if (secSize < 8 || secOff + secSize > buf.size()) break;

        if (std::memcmp(buf.data() + secOff, "pai1", 4) == 0 && secSize >= 0x1C) {
            uint16_t origFrameSize = rd16(buf.data() + secOff + 8);
            // Skip 0-frame or 1-frame state toggle animations (e.g., SystemAppletPos, TimeFormat)
            if (origFrameSize <= 1) return false;

            uint16_t newFrameSize = uint16_t(std::max(2.0f, std::round(float(origFrameSize) * timeScale)));
            wr16(buf.data() + secOff + 8, newFrameSize);

            uint16_t entryCount = rd16(buf.data() + secOff + 14);
            uint32_t entryTableOff = rd32(buf.data() + secOff + 16);

            for (uint16_t e = 0; e < entryCount; ++e) {
                size_t ptrPos = secOff + entryTableOff + size_t(e) * 4;
                if (ptrPos + 4 > secOff + secSize) break;
                size_t entryOff = secOff + rd32(buf.data() + ptrPos);
                if (entryOff + 0x24 > secOff + secSize) continue;

                // Entry header: 28-byte name (0x00..0x1B), u8 tagCount (0x1C), u8 target (0x1D), u16 pad (0x1E), u32 tagTableOff (0x20)
                uint8_t tagCount = buf[entryOff + 0x1C];
                uint32_t tagTableRel = rd32(buf.data() + entryOff + 0x20);
                // In standard FLAN, tag offset table starts right at entryOff + 0x20 (or relative to entryOff)
                // Wait: in Switch FLAN (v1.3+), pai1 entry header is:
                // char name[28], u8 tagCount, u8 targetType, u16 pad -> total 0x20 bytes, followed directly by u32 tagOffsets[tagCount]!
                (void)tagTableRel;
                size_t tagOffsetsBase = entryOff + 0x20;

                for (uint8_t t = 0; t < tagCount; ++t) {
                    if (tagOffsetsBase + size_t(t) * 4 + 4 > secOff + secSize) break;
                    size_t tagOff = entryOff + rd32(buf.data() + tagOffsetsBase + size_t(t) * 4);
                    if (tagOff + 8 > secOff + secSize) continue;

                    // Tag header: char magic[4], u8 animContentCount, u8 pad[3], u32 contentOffsets[animContentCount]
                    uint8_t contentCount = buf[tagOff + 4];
                    size_t contentOffsetsBase = tagOff + 8;

                    for (uint8_t c = 0; c < contentCount; ++c) {
                        if (contentOffsetsBase + size_t(c) * 4 + 4 > secOff + secSize) break;
                        size_t contentOff = tagOff + rd32(buf.data() + contentOffsetsBase + size_t(c) * 4);
                        if (contentOff + 12 > secOff + secSize) continue;

                        // AnimContent: u8 index (0), u8 animTarget (1), u8 dataType (2), u8 pad (3),
                        //              u16 keyCount (4), u16 pad2 (6), u32 keyTableOff (8)
                        uint8_t dataType = buf[contentOff + 2];
                        uint16_t keyCount = rd16(buf.data() + contentOff + 4);
                        uint32_t keyTableOff = rd32(buf.data() + contentOff + 8);
                        size_t keyBase = contentOff + keyTableOff;

                        if (dataType == 1) {
                            // StepKey: float frame (4), u16 value (2), u16 pad (2) -> 8 bytes each
                            for (uint16_t k = 0; k < keyCount; ++k) {
                                size_t kp = keyBase + size_t(k) * 8;
                                if (kp + 8 > secOff + secSize) break;
                                float frame = rdf32(buf.data() + kp);
                                wrf32(buf.data() + kp, frame * timeScale);
                            }
                        } else if (dataType == 2) {
                            // HermiteKey: float frame (4), float value (4), float slope (4) -> 12 bytes each
                            for (uint16_t k = 0; k < keyCount; ++k) {
                                size_t kp = keyBase + size_t(k) * 12;
                                if (kp + 12 > secOff + secSize) break;
                                float frame = rdf32(buf.data() + kp);
                                float slope = rdf32(buf.data() + kp + 8);
                                wrf32(buf.data() + kp, frame * timeScale);
                                wrf32(buf.data() + kp + 8, slope / timeScale);
                            }
                        }
                    }
                }
            }
            return true;
        }
        secOff += secSize;
    }
    return false;
}

} // namespace bflan
