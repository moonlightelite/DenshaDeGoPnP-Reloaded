// Inspect one original train-model .dat and its recursive DAT/PDB layers.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "assets/allz.h"
#include "assets/dat_loader.h"
#include "assets/texture_mesh.h"

using namespace dgf;

static std::vector<uint8_t> readFile(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>()};
}

static void dumpContainer(const char* label, const std::vector<uint8_t>& bytes) {
    std::printf("%s bytes=%zu", label, bytes.size());
    try {
        auto c = parseDat(bytes.data(), bytes.size());
        std::printf(" entries=%u\n", c.entryCount);
        for (uint32_t i = 0; i < c.entryCount; ++i) {
            auto raw = c.getRawData(i);
            std::printf("  [%u] off=%u size=%u raw=%zu", i, c.entries[i].offset,
                        c.entries[i].size, raw.size());
            if (c.isNestedDat(i)) std::printf(" nested-DAT");
            if (c.isAllzCompressed(i)) std::printf(" ALLZ");
            std::printf("\n");
            try {
                auto child = c.getEntryData(i);
                if (child.size() >= 4 && std::memcmp(child.data(), "DAT\0", 4) == 0) {
                    auto nested = parseDat(child.data(), child.size());
                    std::printf("      child entries=%u\n", nested.entryCount);
                    for (uint32_t j = 0; j < nested.entryCount; ++j) {
                        auto grand = nested.getEntryData(j);
                        std::printf("        [%u] off=%u size=%u data=%zu magic=%.4s\n",
                                    j, nested.entries[j].offset, nested.entries[j].size,
                                    grand.size(), grand.size() >= 4 ?
                                    reinterpret_cast<const char*>(grand.data()) : "");
                        std::printf("          head:");
                        for (size_t k = 0; k < std::min<size_t>(16, grand.size()); ++k)
                            std::printf(" %02x", grand[k]);
                        std::printf("\n");
                        if ((i == 0 && j == 0) || (i == 1 && j == 0)) {
                            for (size_t off = 0; off < std::min<size_t>(0x100, grand.size()); off += 4) {
                                uint32_t word = 0;
                                std::memcpy(&word, grand.data() + off, 4);
                                float f = 0.0f;
                                std::memcpy(&f, &word, 4);
                                std::printf("          t+0x%02zx: %08x (% .6g)\n", off, word, f);
                            }
                        }
                        if (i >= 1 && i <= 4 && j == 0 && grand.size() >= 0x30) {
                            std::printf("          model record slots:\n");
                            try {
                                auto slots = parsePdbModelRecordDirectory(
                                    grand.data(), grand.size());
                                for (int pass = 1; pass <= 3; ++pass) {
                                    const auto& slot = slots.slots[pass];
                                    if (slot.size == 0) continue;
                                    auto env = parsePdbPassEnvelope(
                                        grand.data() + slot.offset, slot.size);
                                    std::printf("            pass%d off=0x%x size=0x%x hdr=0x%zx payload=0x%zx\n",
                                                pass, slot.offset, slot.size,
                                                env.headerSize, env.payload.size());
                                    for (size_t k = 0; k < std::min<size_t>(64, env.payload.size()); k += 4) {
                                        uint32_t word = 0;
                                        std::memcpy(&word, env.payload.data() + k, 4);
                                        std::printf("              p+0x%02zx: %08x\n", k, word);
                                    }
                                    if (env.payload.size() > 176) {
                                        std::printf("              raw-bytes b0..df:");
                                        for (size_t k = 0xb0;
                                             k < std::min<size_t>(0xe0, env.payload.size());
                                             ++k) {
                                            std::printf(" %02x", env.payload[k]);
                                        }
                                        std::printf("\n");
                                        std::printf("              after-bound-prefix:\n");
                                        for (size_t k = 176;
                                             k < std::min<size_t>(240, env.payload.size());
                                             k += 4) {
                                            uint32_t word = 0;
                                            std::memcpy(&word, env.payload.data() + k, 4);
                                            std::printf("              p+0x%02zx: %08x\n", k, word);
                                        }
                                        std::printf("              db2-header-candidate:\n");
                                        for (size_t k = 0x190;
                                             k < std::min<size_t>(0x1f0, env.payload.size());
                                             k += 4) {
                                            uint32_t word = 0;
                                            std::memcpy(&word, env.payload.data() + k, 4);
                                            std::printf("              p+0x%03zx: %08x\n", k, word);
                                        }
                                    }
                                }
                            } catch (const std::exception& e) {
                                std::printf("            model record error: %s\n", e.what());
                            }
                        }
                        if (i == 0 && j == 0) {
                            std::printf("          head:");
                            for (size_t k = 0; k < std::min<size_t>(48, grand.size()); ++k)
                                std::printf(" %02x", grand[k]);
                            std::printf("\n");
                            for (size_t off = 0; off + 4 <= grand.size() && off < 0x90; off += 4) {
                                uint32_t word = 0;
                                std::memcpy(&word, grand.data() + off, 4);
                                std::printf("          +0x%02zx: %08x\n", off, word);
                            }
                        }
                        if (i == 0 && j == 0) {
                            try {
                                auto slots = parsePdbModelRecordDirectory(grand.data(), grand.size());
                                std::printf("          PDB slots=%zu: ", slots.slots.size());
                                for (const auto& slot : slots.slots)
                                    std::printf("{%u,%u} ", slot.offset, slot.size);
                                std::printf("\n");
                            } catch (const std::exception& e) {
                                std::printf("          not PDB directory: %s\n", e.what());
                            }
                        }
                    }
                } else if (child.size() >= 4 && std::memcmp(child.data(), "ALMS", 4) == 0) {
                    auto ams = parseAmsResource(child.data(), child.size());
                    std::printf("      ALMS v%u mats=%u tex=%u blocks=%zu\n",
                                ams.header.version, ams.header.materialCount,
                                ams.header.textureCount, ams.blocks.size());
                }
            } catch (const std::exception& e) {
                std::printf("      child decode error: %s\n", e.what());
            }
        }
    } catch (const std::exception& e) {
        std::printf(" parse error: %s\n", e.what());
    }
}

int main(int argc, char** argv) {
    const std::string path = argc > 1 ? argv[1] : "../dgtyp3zzzz.tar/Data/cddata/trm2/osa01_1.dat";
    const auto raw = readFile(path);
    if (raw.empty()) {
        std::printf("cannot read %s\n", path.c_str());
        return 1;
    }
    std::printf("path=%s raw=%zu\n", path.c_str(), raw.size());
    try {
        const auto decoded = allzDecompress(raw.data(), raw.size());
        dumpContainer("root", decoded);
    } catch (const std::exception& e) {
        std::printf("ALLZ error: %s\n", e.what());
        return 1;
    }
    return 0;
}
