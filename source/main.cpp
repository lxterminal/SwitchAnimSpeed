#include <switch.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>
#include <fstream>
#include <sys/stat.h>

#include "yaz0.hpp"
#include "sarc.hpp"
#include "bflan.hpp"

namespace {

constexpr const char* kResidentSzsPath = "sdmc:/atmosphere/contents/0100000000001000/romfs/lyt/ResidentMenu.szs";
constexpr const char* kBackupSzsPath   = "sdmc:/atmosphere/contents/0100000000001000/romfs/lyt/ResidentMenu.szs.orig.bak";

struct SpeedPreset {
    float multiplier;
    const char* label;
    const char* desc;
};

constexpr SpeedPreset kPresets[] = {
    { 0.50f, "0.50x", "Slow & Smooth (2x duration)" },
    { 0.75f, "0.75x", "Slightly Slower" },
    { 1.00f, "1.00x", "Original Theme Speed (Restore Backup)" },
    { 1.25f, "1.25x", "Slightly Snappier" },
    { 1.50f, "1.50x", "Recommended Fast Feel" },
    { 2.00f, "2.00x", "Very Fast & Snappy" },
    { 3.00f, "3.00x", "Ultra Fast" }
};
constexpr int kPresetCount = sizeof(kPresets) / sizeof(kPresets[0]);

bool file_exists(const char* path) {
    struct stat st{};
    return stat(path, &st) == 0 && S_ISREG(st.st_mode);
}

bool read_file(const char* path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary | std::ios::ate);
    if (!f) return false;
    auto sz = f.tellg();
    if (sz <= 0) return false;
    out.resize(size_t(sz));
    f.seekg(0, std::ios::beg);
    return bool(f.read(reinterpret_cast<char*>(out.data()), sz));
}

bool write_file(const char* path, const std::vector<uint8_t>& data) {
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
    return f.good();
}

bool apply_speed(float speed, std::string& statusOut) {
    if (!file_exists(kResidentSzsPath)) {
        statusOut = "ERROR: ResidentMenu.szs not found! Install a theme with NXThemesInstaller first.";
        return false;
    }

    // Create original backup once so repeated speed changes never accumulate rounding error
    if (!file_exists(kBackupSzsPath)) {
        std::vector<uint8_t> orig;
        if (!read_file(kResidentSzsPath, orig) || !write_file(kBackupSzsPath, orig)) {
            statusOut = "ERROR: Failed to create original backup (.orig.bak).";
            return false;
        }
    }

    std::vector<uint8_t> raw;
    if (!read_file(kBackupSzsPath, raw)) {
        statusOut = "ERROR: Failed to read backup file.";
        return false;
    }

    // Restore 1.0x directly from backup
    if (std::fabs(speed - 1.0f) < 0.001f) {
        if (!write_file(kResidentSzsPath, raw)) {
            statusOut = "ERROR: Failed to restore ResidentMenu.szs.";
            return false;
        }
        statusOut = "OK: Restored original 1.00x theme speed! Press [+] to reboot and apply.";
        return true;
    }

    std::vector<uint8_t> sarcRaw;
    if (yaz0::is_yaz0(raw)) {
        if (!yaz0::decompress(raw, sarcRaw)) {
            statusOut = "ERROR: Yaz0 decompression failed.";
            return false;
        }
    } else {
        sarcRaw = std::move(raw);
    }

    sarc::Archive arc;
    if (!sarc::unpack(sarcRaw, arc)) {
        statusOut = "ERROR: Failed to unpack SARC archive.";
        return false;
    }

    int patchedCount = 0;
    for (auto& entry : arc.entries) {
        if (entry.name.size() >= 6 &&
            entry.name.compare(entry.name.size() - 6, 6, ".bflan") == 0) {
            if (bflan::scale_animation_speed(entry.data, speed)) {
                ++patchedCount;
            }
        }
    }

    auto packed = sarc::pack(arc);
    if (!write_file(kResidentSzsPath, packed)) {
        statusOut = "ERROR: Failed to write patched ResidentMenu.szs.";
        return false;
    }

    char buf[160];
    std::snprintf(buf, sizeof(buf),
                  "OK: Applied %.2fx speed (%d BFLAN animations patched)! Press [+] to reboot.",
                  speed, patchedCount);
    statusOut = buf;
    return true;
}

void trigger_reboot() {
    if (R_SUCCEEDED(spsmInitialize())) {
        spsmShutdown(true); // Atmosphere intercepts reboot -> reboot_payload.bin
        spsmExit();
    }
}

void draw_ui(int selected, const std::string& statusMsg, bool hasTheme, bool hasBackup) {
    consoleClear();
    std::printf("\x1b[1;36m==============================================================\x1b[0m\n");
    std::printf("\x1b[1;37m   SwitchAnimSpeed - HOS Home Menu Animation Speed Switcher\x1b[0m\n");
    std::printf("\x1b[1;36m==============================================================\x1b[0m\n\n");

    std::printf("  Target : %s\n", kResidentSzsPath);
    std::printf("  Theme  : %s   |   Backup: %s\n\n",
                hasTheme ? "\x1b[32mDetected\x1b[0m" : "\x1b[31mNot Found\x1b[0m",
                hasBackup ? "\x1b[32mSaved (.orig.bak)\x1b[0m" : "\x1b[33mWill auto-create\x1b[0m");

    std::printf("  Select animation speed preset:\n\n");
    for (int i = 0; i < kPresetCount; ++i) {
        if (i == selected) {
            std::printf("  \x1b[1;33m> [ %s ]  %s\x1b[0m\n", kPresets[i].label, kPresets[i].desc);
        } else {
            std::printf("    [ %s ]  %s\n", kPresets[i].label, kPresets[i].desc);
        }
    }

    std::printf("\n\x1b[1;36m--------------------------------------------------------------\x1b[0m\n");
    std::printf("  Status: \x1b[1;32m%s\x1b[0m\n", statusMsg.c_str());
    std::printf("\x1b[1;36m--------------------------------------------------------------\x1b[0m\n\n");
    std::printf("  [Up/Down] Choose Speed   [A] Apply   [X] Restore 1.00x\n");
    std::printf("  [+] Reboot to Payload (Apply Now)    [B] Exit\n");
    consoleUpdate(nullptr);
}

} // namespace

int main(int argc, char* argv[]) {
    (void)argc;
    (void)argv;

    consoleInit(nullptr);
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    PadState pad;
    padInitializeDefault(&pad);

    int selected = 4; // Default highlight: 1.50x
    std::string status = "Ready. Choose a speed and press [A] to patch.";

    draw_ui(selected, status, file_exists(kResidentSzsPath), file_exists(kBackupSzsPath));

    while (appletMainLoop()) {
        padUpdate(&pad);
        u64 kDown = padGetButtonsDown(&pad);

        bool dirty = false;
        if (kDown & HidNpadButton_Up) {
            selected = (selected - 1 + kPresetCount) % kPresetCount;
            dirty = true;
        } else if (kDown & HidNpadButton_Down) {
            selected = (selected + 1) % kPresetCount;
            dirty = true;
        } else if (kDown & HidNpadButton_A) {
            status = "Patching ResidentMenu.szs ...";
            draw_ui(selected, status, file_exists(kResidentSzsPath), file_exists(kBackupSzsPath));
            apply_speed(kPresets[selected].multiplier, status);
            dirty = true;
        } else if (kDown & HidNpadButton_X) {
            apply_speed(1.0f, status);
            dirty = true;
        } else if (kDown & HidNpadButton_Plus) {
            status = "Rebooting system to apply new animation speed...";
            draw_ui(selected, status, file_exists(kResidentSzsPath), file_exists(kBackupSzsPath));
            trigger_reboot();
        } else if (kDown & (HidNpadButton_B | HidNpadButton_Minus)) {
            break;
        }

        if (dirty) {
            draw_ui(selected, status, file_exists(kResidentSzsPath), file_exists(kBackupSzsPath));
        }
    }

    consoleExit(nullptr);
    return 0;
}
