#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <cstring>
#include <algorithm>

namespace sarc {

struct Entry {
    uint32_t nameHash = 0;
    std::string name;
    std::vector<uint8_t> data;
};

struct Archive {
    bool littleEndian = true;
    uint32_t hashKey = 0x65;
    std::vector<Entry> entries;
};

inline uint16_t rd16(const uint8_t* p, bool le) {
    return le ? uint16_t(p[0] | (p[1] << 8))
              : uint16_t((p[0] << 8) | p[1]);
}

inline uint32_t rd32(const uint8_t* p, bool le) {
    return le ? (uint32_t(p[0]) | (uint32_t(p[1]) << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24))
              : ((uint32_t(p[0]) << 24) | (uint32_t(p[1]) << 16) | (uint32_t(p[2]) << 8) | uint32_t(p[3]));
}

inline void wr16(std::vector<uint8_t>& buf, size_t off, uint16_t v) {
    buf[off]     = uint8_t(v & 0xFF);
    buf[off + 1] = uint8_t((v >> 8) & 0xFF);
}

inline void wr32(std::vector<uint8_t>& buf, size_t off, uint32_t v) {
    buf[off]     = uint8_t(v & 0xFF);
    buf[off + 1] = uint8_t((v >> 8) & 0xFF);
    buf[off + 2] = uint8_t((v >> 16) & 0xFF);
    buf[off + 3] = uint8_t((v >> 24) & 0xFF);
}

inline size_t align_up(size_t v, size_t a) {
    return (v + a - 1) & ~(a - 1);
}

inline uint32_t calc_hash(const std::string& name, uint32_t key) {
    uint32_t h = 0;
    for (unsigned char c : name) {
        h = h * key + c;
    }
    return h;
}

inline bool unpack(const std::vector<uint8_t>& raw, Archive& out) {
    if (raw.size() < 0x20 || std::memcmp(raw.data(), "SARC", 4) != 0) return false;

    bool le = (raw[6] == 0xFF && raw[7] == 0xFE);
    out.littleEndian = le;
    uint16_t headerLen = rd16(raw.data() + 4, le);
    uint32_t dataOff = rd32(raw.data() + 12, le);

    size_t sfatOff = headerLen;
    if (sfatOff + 12 > raw.size() || std::memcmp(raw.data() + sfatOff, "SFAT", 4) != 0) return false;
    uint16_t nodeCount = rd16(raw.data() + sfatOff + 6, le);
    out.hashKey = rd32(raw.data() + sfatOff + 8, le);

    size_t sfntOff = sfatOff + 12 + size_t(nodeCount) * 16;
    if (sfntOff + 8 > raw.size() || std::memcmp(raw.data() + sfntOff, "SFNT", 4) != 0) return false;
    size_t strBase = sfntOff + 8;

    out.entries.clear();
    out.entries.reserve(nodeCount);

    for (uint16_t i = 0; i < nodeCount; ++i) {
        size_t eOff = sfatOff + 12 + size_t(i) * 16;
        uint32_t hash = rd32(raw.data() + eOff, le);
        uint32_t attr = rd32(raw.data() + eOff + 4, le);
        uint32_t start = rd32(raw.data() + eOff + 8, le);
        uint32_t end = rd32(raw.data() + eOff + 12, le);

        if (size_t(dataOff) + end > raw.size() || end < start) return false;

        Entry ent;
        ent.nameHash = hash;
        if (attr & 0x01000000u) {
            size_t nameOff = strBase + size_t(attr & 0x00FFFFFFu) * 4;
            if (nameOff >= raw.size()) return false;
            size_t nul = nameOff;
            while (nul < raw.size() && raw[nul] != 0) ++nul;
            ent.name.assign(reinterpret_cast<const char*>(raw.data() + nameOff), nul - nameOff);
        }
        ent.data.assign(raw.begin() + dataOff + start, raw.begin() + dataOff + end);
        out.entries.push_back(std::move(ent));
    }
    return true;
}

inline size_t required_alignment(const std::string& name) {
    if (name.size() >= 5 && name.substr(name.size() - 5) == ".bntx") return 0x1000;
    if (name.size() >= 5 && name.substr(name.size() - 5) == ".bnsh") return 0x1000;
    return 0x80;
}

inline std::vector<uint8_t> pack(const Archive& arc) {
    // Keep entries sorted by hash (required by Switch SARC binary search)
    std::vector<const Entry*> sorted;
    sorted.reserve(arc.entries.size());
    for (const auto& e : arc.entries) sorted.push_back(&e);
    std::sort(sorted.begin(), sorted.end(), [](const Entry* a, const Entry* b) {
        return a->nameHash < b->nameHash;
    });

    // Build SFNT string table
    std::vector<uint8_t> sfntStrings;
    std::vector<uint32_t> nameWordOffsets;
    nameWordOffsets.reserve(sorted.size());
    for (const Entry* e : sorted) {
        nameWordOffsets.push_back(uint32_t(sfntStrings.size() / 4));
        sfntStrings.insert(sfntStrings.end(), e->name.begin(), e->name.end());
        sfntStrings.push_back(0);
        while (sfntStrings.size() % 4 != 0) sfntStrings.push_back(0);
    }

    size_t headerLen = 0x14;
    size_t sfatLen = 0x0C + sorted.size() * 0x10;
    size_t sfntLen = 0x08 + sfntStrings.size();
    size_t dataBase = align_up(headerLen + sfatLen + sfntLen, 0x1000);

    // Layout data section
    std::vector<uint32_t> dataStarts(sorted.size()), dataEnds(sorted.size());
    size_t curRel = 0;
    for (size_t i = 0; i < sorted.size(); ++i) {
        size_t al = required_alignment(sorted[i]->name);
        curRel = align_up(curRel, al);
        dataStarts[i] = uint32_t(curRel);
        curRel += sorted[i]->data.size();
        dataEnds[i] = uint32_t(curRel);
    }

    size_t totalSize = dataBase + curRel;
    std::vector<uint8_t> out(totalSize, 0);

    // SARC header (Little Endian)
    std::memcpy(out.data(), "SARC", 4);
    wr16(out, 4, 0x0014);
    wr16(out, 6, 0xFEFF);
    wr32(out, 8, uint32_t(totalSize));
    wr32(out, 12, uint32_t(dataBase));
    wr16(out, 16, 0x0100);

    // SFAT header
    size_t sfatOff = headerLen;
    std::memcpy(out.data() + sfatOff, "SFAT", 4);
    wr16(out, sfatOff + 4, 0x000C);
    wr16(out, sfatOff + 6, uint16_t(sorted.size()));
    wr32(out, sfatOff + 8, arc.hashKey);

    for (size_t i = 0; i < sorted.size(); ++i) {
        size_t eOff = sfatOff + 12 + i * 16;
        uint32_t hash = sorted[i]->nameHash ? sorted[i]->nameHash : calc_hash(sorted[i]->name, arc.hashKey);
        wr32(out, eOff, hash);
        wr32(out, eOff + 4, 0x01000000u | (nameWordOffsets[i] & 0x00FFFFFFu));
        wr32(out, eOff + 8, dataStarts[i]);
        wr32(out, eOff + 12, dataEnds[i]);
    }

    // SFNT header + strings
    size_t sfntOff = sfatOff + sfatLen;
    std::memcpy(out.data() + sfntOff, "SFNT", 4);
    wr16(out, sfntOff + 4, 0x0008);
    if (!sfntStrings.empty()) {
        std::memcpy(out.data() + sfntOff + 8, sfntStrings.data(), sfntStrings.size());
    }

    // Copy file payloads
    for (size_t i = 0; i < sorted.size(); ++i) {
        if (!sorted[i]->data.empty()) {
            std::memcpy(out.data() + dataBase + dataStarts[i], sorted[i]->data.data(), sorted[i]->data.size());
        }
    }

    return out;
}

} // namespace sarc
