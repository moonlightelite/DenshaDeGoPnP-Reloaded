// asset_test.cpp — Asset loader tests (DAT container, ALAR archive).
// Tests the .dat tagged resource loader and ALAR archive loader against real game data.

#include "../src/assets/allz.h"
#include "../src/assets/alar.h"
#include "../src/assets/dat_loader.h"
#include "../src/assets/map_data.h"
#include "../src/assets/motion.h"
#include "../src/assets/alsn.h"
#include "../src/assets/texture_mesh.h"
#include <cstdio>
#include <cstdlib>
#include <array>
#include <fstream>
#include <vector>
#include <string>
#include <stdexcept>

static std::vector<uint8_t> readFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)),
                                std::istreambuf_iterator<char>());
}

// Keep corpus-backed tests independent of whether they are launched from the
// source tree or the build directory. The clean-room checkout and the RE/data
// checkout are siblings under $HOME/code in this workspace, while CI or
// another local checkout may provide only one of the relative layouts.
static std::string resolveGameDataPath(const char* suffix) {
    const std::array<std::string, 3> roots = {
        "../../dgtyp3zzzz.tar/",
        "../dgtyp3zzzz.tar/",
        "$HOME/code/dgtyp3zzzz.tar/",
    };
    for (const auto& root : roots) {
        const std::string candidate = root + suffix;
        std::ifstream f(candidate, std::ios::binary);
        if (f) return candidate;
    }
    return {};
}

static void test_pdb_pass_envelope() {
    // TdbRendModel*: sizeScale=6 gives 0x30 bytes; flag bit 0 adds 0x80.
    std::vector<uint8_t> pass(0xb0, 0);
    pass[0] = 1;
    pass[1] = 6;
    pass[0xaf] = 0xa5;
    const auto parsed = dgf::parsePdbPassEnvelope(pass.data(), pass.size());
    if (parsed.flags != 1 || parsed.sizeScale != 6 || parsed.headerSize != 0xb0 ||
        parsed.header.size() != 0xb0 || !parsed.payload.empty()) {
        throw std::runtime_error("PDB pass envelope parse mismatch");
    }

    pass.push_back(0x5a);
    const auto withPayload = dgf::parsePdbPassEnvelope(pass.data(), pass.size());
    if (withPayload.headerSize != 0xb0 || withPayload.payload.size() != 1 ||
        withPayload.payload[0] != 0x5a) {
        throw std::runtime_error("PDB pass payload boundary mismatch");
    }
    printf("[PASS] PDB/TDB pass envelope preserves computed header and raw DB2 payload\n");
}

static void test_alar_descriptor_metadata() {
    auto put16 = [](std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    };
    auto put32 = [](std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    };

    // v2: the native handler masks the descriptor range word to 24 bits and
    // derives the inline name/hash from payload_offset when its sign bit is set.
    std::vector<uint8_t> v2(0x90, 0);
    put32(v2, 0, dgf::kAlarMagic);
    v2[4] = 2;
    v2[5] = 0x60; // sorted + name-hash archive flags
    put16(v2, 6, 1);
    put32(v2, 8, 0x100);
    put32(v2, 12, 0x200);
    put32(v2, 16, 0x44500000);
    put32(v2, 20, 0x80);
    put32(v2, 24, 4);
    put32(v2, 28, 0x80000007);
    std::memcpy(v2.data() + 0x5e, "v2", 3);
    put16(v2, 0x7e, 0x1234);
    std::memcpy(v2.data() + 0x80, "DATA", 4);
    const auto parsed2 = dgf::loadAlarV2(v2.data(), v2.size());
    if (parsed2.size() != 1 || parsed2[0].rangeCount != 7 ||
        parsed2[0].entryFlags != 0x80 || !parsed2[0].hasNameHash ||
        parsed2[0].nameHash != 0x1234 || parsed2[0].name != "v2" ||
        parsed2[0].uncompressedSize != 4) {
        throw std::runtime_error("ALAR v2 descriptor metadata mismatch");
    }

    // v3: the native handler resolves 18-byte descriptors through the u16
    // offset table at +0x12 and takes the name/hash from descriptor +0x12/+0x10.
    std::vector<uint8_t> v3(0x60, 0);
    put32(v3, 0, dgf::kAlarMagic);
    v3[4] = 3;
    v3[5] = 0x44; // separate-entry + name-hash flags
    put16(v3, 6, 1);
    put32(v3, 8, 0x300);
    put32(v3, 12, 0x400);
    put16(v3, 16, 0x14); // header size
    put16(v3, 18, 0x14); // descriptor offset table[0]
    put32(v3, 0x14, 0x43500000);
    put32(v3, 0x18, 0x50);
    put32(v3, 0x1c, 4);
    put32(v3, 0x20, 0x80000003);
    put16(v3, 0x24, 0x5678);
    std::memcpy(v3.data() + 0x26, "v3", 3);
    std::memcpy(v3.data() + 0x50, "DATA", 4);
    const auto parsed3 = dgf::loadAlarV3(v3.data(), v3.size());
    if (parsed3.size() != 1 || parsed3[0].rangeCount != 3 ||
        parsed3[0].entryFlags != 0x80 || !parsed3[0].hasNameHash ||
        parsed3[0].nameHash != 0x5678 || parsed3[0].name != "v3" ||
        parsed3[0].offset != 0x50) {
        throw std::runtime_error("ALAR v3 descriptor metadata mismatch");
    }
    printf("[PASS] ALAR v2/v3 range, flags, inline names, hashes, and descriptor indirection\n");
}

static void test_alig_header_layouts() {
    auto put16 = [](std::vector<uint8_t>& bytes, size_t offset, uint16_t value) {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    };
    auto put32 = [](std::vector<uint8_t>& bytes, size_t offset, uint32_t value) {
        std::memcpy(bytes.data() + offset, &value, sizeof(value));
    };

    std::vector<uint8_t> mode0(28, 0);
    put32(mode0, 0, dgf::kAligMagic);
    mode0[4] = 0;
    mode0[5] = 1;
    put16(mode0, 6, 16);
    put32(mode0, 8, 0x12345678);
    put32(mode0, 0x10, 640);
    put32(mode0, 0x14, 480);
    put16(mode0, 0x18, 0x20);
    put16(mode0, 0x1a, 0x40);
    const auto parsed0 = dgf::parseAligHeader(mode0.data(), mode0.size());
    if (parsed0.headerSize != 28 || parsed0.mipCount != 1 || parsed0.width != 640 ||
        parsed0.height != 480 || parsed0.paletteDataOffset != 0x20 ||
        parsed0.imageDataOffset != 0x40 || parsed0.paletteEntryCount != 16 ||
        parsed0.rawHeader.size() != 28) {
        throw std::runtime_error("ALIG mode-0 header parse mismatch");
    }

    std::vector<uint8_t> mode1(32, 0);
    put32(mode1, 0, dgf::kAligMagic);
    mode1[4] = 1;
    mode1[5] = 0x20;
    put16(mode1, 6, 4);
    put32(mode1, 0x10, 1024);
    put32(mode1, 0x14, 256);
    put16(mode1, 0x18, 3);
    put16(mode1, 0x1a, 0x30);
    put32(mode1, 0x1c, 0x100);
    const auto parsed1 = dgf::parseAligHeader(mode1.data(), mode1.size());
    if (parsed1.headerSize != 32 || parsed1.mipCount != 3 || parsed1.width != 1024 ||
        parsed1.height != 256 || parsed1.paletteDataOffset != 0x30 ||
        parsed1.firstMipDataOffset != 0x100 || parsed1.paletteEntryCount != 0x10004) {
        throw std::runtime_error("ALIG mode-1 header parse mismatch");
    }

    std::vector<uint8_t> mode2(32, 0);
    put32(mode2, 0, dgf::kAligMagic);
    mode2[4] = 2;
    mode2[5] = 0x60;
    put16(mode2, 6, 8);
    put16(mode2, 0x10, 320);
    put16(mode2, 0x12, 200);
    put16(mode2, 0x14, 4);
    put16(mode2, 0x16, 0x28);
    put16(mode2, 0x18, 0x10);
    put16(mode2, 0x1a, 0x55aa);
    put32(mode2, 0x1c, 0x200);
    const auto parsed2 = dgf::parseAligHeader(mode2.data(), mode2.size());
    if (parsed2.width != 320 || parsed2.height != 200 || parsed2.width16 != 320 ||
        parsed2.height16 != 200 || parsed2.mipCount != 4 ||
        parsed2.paletteDataOffset != 0x28 || parsed2.inlineCopySize != 0x10 ||
        parsed2.reserved1 != 0x55aa || parsed2.firstMipDataOffset != 0x200 ||
        parsed2.paletteEntryCount != 0x30008) {
        throw std::runtime_error("ALIG mode-2 header parse mismatch");
    }
    printf("[PASS] ALIG parser preserves mode-0/1/2 header layouts and palette-count extensions\n");
}

static void test_txm_memory_sizes() {
    if (dgf::txmImageMemorySize(3, 5, 0) != 60 ||
        dgf::txmImageMemorySize(3, 5, 1) != 45 ||
        dgf::txmImageMemorySize(3, 5, 2) != 30 ||
        dgf::txmImageMemorySize(3, 5, 0x14) != 7 ||
        dgf::txmImageMemorySize(3, 5, 0x13) != 0 ||
        dgf::txmImageMemorySize(3, 5, 0x3a) != 30) {
        throw std::runtime_error("TXM format size switch mismatch");
    }

    dgf::TxmHeader header{};
    header.imageMemoryFormat = 1;
    header.imageWidth = 3;
    header.imageHeight = 5;
    header.clutMemoryFormat = 0x14;
    header.clutWidth = 3;
    header.clutHeight = 5;
    // 16-byte header + round16(7-byte CLUT) + 45-byte RGB image.
    if (dgf::txmDataSize(header) != 16 + 16 + 45) {
        throw std::runtime_error("TXM header/data boundary mismatch");
    }
    printf("[PASS] TXM format sizes and rounded CLUT/image data boundary match native consumers\n");
}

static void test_ktx_v1_etc1() {
    std::vector<uint8_t> ktx(0x4c, 0);
    std::memcpy(ktx.data(), dgf::kKtxV1Identifier, sizeof(dgf::kKtxV1Identifier));
    const uint32_t littleEndian = 0x04030201;
    const uint32_t etc1 = dgf::kKtxEtc1Rgb8Oes;
    const uint32_t width = 8;
    const uint32_t height = 4;
    const uint32_t imageSize = 4;
    std::memcpy(ktx.data() + 0x0c, &littleEndian, 4);
    std::memcpy(ktx.data() + 0x1c, &etc1, 4);
    std::memcpy(ktx.data() + 0x24, &width, 4);
    std::memcpy(ktx.data() + 0x28, &height, 4);
    const uint32_t keyValueBytes = 4;
    std::memcpy(ktx.data() + 0x3c, &keyValueBytes, 4);
    std::memcpy(ktx.data() + 0x44, &imageSize, 4);
    ktx[0x48] = 0xde;
    ktx[0x49] = 0xad;
    ktx[0x4a] = 0xbe;
    ktx[0x4b] = 0xef;

    const auto header = dgf::parseKtxV1Header(ktx.data(), ktx.size());
    const auto image = dgf::extractKtxV1Image(ktx.data(), ktx.size(), header);
    if (header.pixelWidth != 8 || header.pixelHeight != 4 ||
        header.bytesOfKeyValueData != 4 || header.nativeImageSectionOffset != 0x44 ||
        !header.nativeEtc1Supported() || image != std::vector<uint8_t>({0xde, 0xad, 0xbe, 0xef})) {
        throw std::runtime_error("KTX v1 ETC1 header/image parse mismatch");
    }
    printf("[PASS] KTX v1 preserves native ETC1 format gate and fixed +0x44 image section\n");
}

static void test_alms_versioned_layout() {
    dgf::AlmsHeader v1{};
    v1.version = 1;
    v1.meshBlockCount = 3;
    v1.meshBlockRepeat = 0;
    v1.materialRecordWords = 12;
    const auto layout1 = dgf::resolveAlmsLayout(v1);
    if (layout1.materialTableOffset != 0x0c || layout1.textureIdTableOffset != 0x0e ||
        layout1.meshBlockOffsetTable != 0x12 || layout1.hasShaderTable ||
        layout1.actualMeshBlockCount != 3 || layout1.effectiveMeshBlockRepeat != 1 ||
        layout1.materialRecordStrideBytes != 8 || layout1.hasBounds) {
        throw std::runtime_error("ALMS v1 layout resolution mismatch");
    }

    dgf::AlmsHeader v7{};
    v7.version = 7;
    v7.meshBlockCount = 2;
    v7.meshBlockRepeat = 3;
    v7.materialRecordWords = 20;
    const auto layout7 = dgf::resolveAlmsLayout(v7);
    if (layout7.materialTableOffset != 0x1c || layout7.textureIdTableOffset != 0x1e ||
        layout7.meshBlockOffsetTable != 0x22 || layout7.actualMeshBlockCount != 6 ||
        layout7.materialRecordStrideBytes != 20 || layout7.hasShaderTable ||
        !layout7.hasBounds) {
        throw std::runtime_error("ALMS v7 layout resolution mismatch");
    }

    dgf::AlmsHeader v10{};
    v10.version = 10;
    v10.meshBlockCount = 2;
    v10.meshBlockRepeat = 4;
    v10.materialRecordWords = 6;
    v10.shaderCount = 3;
    v10.shaderIdTableOffset = 0x24;
    const auto layout10 = dgf::resolveAlmsLayout(v10);
    if (layout10.actualMeshBlockCount != 8 || layout10.materialRecordStrideBytes != 24 ||
        !layout10.hasShaderTable || layout10.shaderCount != 3 ||
        layout10.shaderIdTableOffset != 0x24) {
        throw std::runtime_error("ALMS v10 layout resolution mismatch");
    }

    std::vector<uint8_t> table(12, 0);
    const uint32_t ids[] = {0x01020304, 0xaabbccdd, 0x00000000};
    std::memcpy(table.data(), ids, sizeof(ids));
    const auto parsed = dgf::parseAlmsU32Table(table.data(), table.size(), 0, 3);
    if (parsed.size() != 3 || parsed[0] != ids[0] || parsed[1] != ids[1] || parsed[2] != ids[2]) {
        throw std::runtime_error("ALMS u32 table parse mismatch");
    }

    dgf::AlmsHeader materialHeader{};
    materialHeader.version = 2;
    materialHeader.materialCount = 1;
    materialHeader.materialRecordWords = 0;
    std::vector<uint8_t> materialBytes(0x24, 0);
    materialBytes[0x1c] = 0x33;
    materialBytes[0x1d] = 0x22;
    materialBytes[0x1e] = 0x11;
    materialBytes[0x1f] = 0xff;
    materialBytes[0x20] = 2;
    materialBytes[0x21] = 0xff;
    const uint16_t materialIndex = 7;
    std::memcpy(materialBytes.data() + 0x22, &materialIndex, sizeof(materialIndex));
    const auto legacyMaterial = dgf::parseAlmsMaterialRecord(
        materialBytes.data(), materialBytes.size(), materialHeader, 0);
    if (!legacyMaterial.legacyFixedLayout || legacyMaterial.packedColor != 0xff112233 ||
        legacyMaterial.textureSlot0 != 2 || legacyMaterial.textureSlot1 != -1 ||
        legacyMaterial.materialIndex != 7 || legacyMaterial.raw.size() != 8) {
        throw std::runtime_error("ALMS legacy material record mismatch");
    }

    dgf::AlmsHeader materialHeader4{};
    materialHeader4.version = 4;
    materialHeader4.materialCount = 1;
    materialHeader4.materialRecordWords = 16;
    std::vector<uint8_t> materialBytes4(0x1c + 16, 0);
    materialBytes4[0x1c + 4] = 1;
    materialBytes4[0x1c + 5] = 2;
    materialBytes4[0x1c + 6] = 3;
    materialBytes4[0x1c + 7] = 4;
    const uint32_t parameterToken = 0x12345678;
    std::memcpy(materialBytes4.data() + 0x1c + 8, &parameterToken, 4);
    std::memcpy(materialBytes4.data() + 0x1c + 12, &materialIndex, 2);
    const auto material4 = dgf::parseAlmsMaterialRecord(
        materialBytes4.data(), materialBytes4.size(), materialHeader4, 0);
    if (!material4.legacyFixedLayout || material4.textureSlot2 != 3 ||
        material4.textureSlot3 != 4 || material4.materialParameterToken != parameterToken ||
        material4.materialIndex != 7) {
        throw std::runtime_error("ALMS v4 material record mismatch");
    }

    dgf::AlmsHeader materialHeader10{};
    materialHeader10.version = 10;
    materialHeader10.materialCount = 1;
    materialHeader10.materialRecordWords = 8; // v10 stride = 8 * 4 bytes
    std::vector<uint8_t> materialBytes10(0x1c + 32, 0);
    auto* variable = materialBytes10.data() + 0x1c;
    variable[0] = 0xf5; // alternate color, two layers, index, opaque, stencil, sampler
    variable[1] = 0x09; // shader token + aligned parameter block
    variable[4] = 0x10;
    variable[5] = 0x20;
    variable[6] = 1;
    variable[7] = 2;
    variable[8] = 1;
    variable[9] = 2;
    const uint16_t variableIndex = 11;
    std::memcpy(variable + 10, &variableIndex, 2);
    variable[16] = 0x7f; // stencil mode byte
    variable[17] = 0x21;
    variable[18] = 0x43;
    const uint32_t variableShader = 0x55667788;
    std::memcpy(variable + 19, &variableShader, 4);
    const auto material10 = dgf::parseAlmsMaterialRecord(
        materialBytes10.data(), materialBytes10.size(), materialHeader10, 0);
    if (!material10.variableFlagLayout || material10.textureLayerCount != 2 ||
        material10.variableTextureSlots != std::vector<int8_t>({1, 2}) ||
        !material10.hasVariableMaterialIndex || material10.materialIndex != 11 ||
        !material10.hasStencilMode || material10.stencilMode != 0x7f ||
        material10.samplerNibbles != std::vector<uint8_t>({0x21, 0x43}) ||
        !material10.hasShaderId || material10.shaderId != variableShader ||
        !material10.hasParameterBlock || material10.parameterBlockOffset != 24) {
        throw std::runtime_error("ALMS v5+ material record mismatch");
    }
    printf("[PASS] ALMS versioned table offsets, ID tables, and v0..v5+ material envelopes match native loaders\n");
}

static void test_real_pdb_model_directory() {
    const auto path = resolveGameDataPath("Data/cddata/3d/car_pdb.dat");
    const auto raw = readFile(path.c_str());
    if (raw.empty()) {
        printf("[SKIP] Could not read car_pdb.dat — skipping PDB directory test\n");
        return;
    }
    const int32_t uncompressedSize = dgf::allzHeaderCheck(raw.data(), raw.size());
    if (uncompressedSize < 0) {
        throw std::runtime_error("car_pdb.dat is not ALLZ-compressed");
    }
    const auto decompressed = dgf::allzDecompress(raw.data(), raw.size());
    const auto outer = dgf::parseDat(decompressed.data(), decompressed.size());
    if (outer.entryCount != 108 || outer.entries.size() != 108) {
        throw std::runtime_error("car_pdb.dat outer directory mismatch");
    }

    const auto modelBytes = outer.getEntryData(0);
    const auto model = dgf::parsePdbModelRecordDirectory(modelBytes.data(), modelBytes.size());
    if (model.entryCount != 4 || model.slots.size() != 4 ||
        model.slots[0].offset != 48 || model.slots[0].size != 128 ||
        model.slots[1].offset != 176 || model.slots[1].size != 9664 ||
        model.slots[2].offset != 9840 || model.slots[2].size != 0 ||
        model.slots[3].offset != 9840 || model.slots[3].size != 416 ||
        !model.slots[2].empty()) {
        throw std::runtime_error("car_pdb.dat model pass directory mismatch");
    }
    const auto pass1 = dgf::parsePdbPassEnvelope(
        modelBytes.data() + model.slots[1].offset, model.slots[1].size);
    if (pass1.flags != 1 || pass1.sizeScale != 6 || pass1.headerSize != 176 ||
        pass1.payload.size() != 9488) {
        throw std::runtime_error("car_pdb.dat pass-1 envelope mismatch");
    }
    printf("[PASS] car_pdb.dat PDB directory: 108 models, four slots, pass-1 payload=%zu bytes\n",
           pass1.payload.size());
}

static void test_alod_node_property_refs() {
    // Synthetic node at directory offset 0x20 (header begins at 0x1c).
    std::vector<uint8_t> resource(0x70, 0);
    dgf::AlodV2NodeHeader header{};
    header.nodeId = 7;
    header.classId = 0x2020444d;
    header.propertyRecordCount = 2;
    header.controllerRecordCount = 1;
    header.collisionCount = 1;
    std::memcpy(resource.data() + 0x1c, &header, sizeof(header));

    // Node-local offset table starts at directory+0x0c. The third entry is
    // the controller record and is not returned by the property parser.
    const uint16_t valueOffsets[] = {0x20, 0x24, 0x28, 0x3c};
    std::memcpy(resource.data() + 0x2c, valueOffsets, sizeof(valueOffsets));
    resource[0x34] = 4;
    resource[0x35] = 9;
    resource[0x40] = 0xaa;
    resource[0x44] = 0xbb;

    // Controller record referenced by the third offset-table token.
    const uint32_t controllerType = 0x20204443;
    std::memcpy(resource.data() + 0x4c, &controllerType, sizeof(controllerType));
    resource[0x50] = 1; // one node/property reference
    resource[0x51] = 1; // one authored tail byte
    const uint32_t referencedNode = 42;
    const uint16_t referencedProperty = 3;
    std::memcpy(resource.data() + 0x52, &referencedNode, sizeof(referencedNode));
    std::memcpy(resource.data() + 0x56, &referencedProperty, sizeof(referencedProperty));
    resource[0x58] = 0xee;
    const uint32_t collisionType = 0x52494332;
    std::memcpy(resource.data() + 0x60, &collisionType, sizeof(collisionType));

    const auto refs = dgf::parseAlodV2NodePropertyRefs(resource.data(), resource.size(), 0x20);
    if (refs.size() != 2 || refs[0].propertyIndex != 4 || refs[1].propertyIndex != 9 ||
        refs[0].valueOffset != 0x40 || refs[1].valueOffset != 0x44 ||
        refs[0].valueOffsetToken != 0x20 || refs[1].valueOffsetToken != 0x24) {
        throw std::runtime_error("ALOD node property reference parse mismatch");
    }
    const auto parentBinding = dgf::classifyAlodPropertyName("ParentNodeID");
    const auto textureBinding = dgf::classifyAlodPropertyName("Texture1ID");
    const auto meshBinding = dgf::classifyAlodPropertyName("MeshID");
    const auto positionBinding = dgf::classifyAlodPropertyName("Position");
    const auto pos2dCompositeBinding = dgf::classifyAlodPropertyName("Pos2D");
    const auto pos2dBinding = dgf::classifyAlodPropertyName("2DPos");
    const auto eulerBinding = dgf::classifyAlodPropertyName("Euler");
    const auto eulerOrderBinding = dgf::classifyAlodPropertyName("EulerRotOrder");
    const auto quatBinding = dgf::classifyAlodPropertyName("Quat");
    const auto scaleBinding = dgf::classifyAlodPropertyName("Scale");
    const auto markerBinding = dgf::classifyAlodPropertyName("Marker");
    const auto hflipBinding = dgf::classifyAlodPropertyName("HFlip");
    const auto vflipBinding = dgf::classifyAlodPropertyName("VFlip");
    if (parentBinding.kind != dgf::AlodPropertyKind::ParentNodeId ||
        textureBinding.kind != dgf::AlodPropertyKind::TextureId ||
        textureBinding.slot != 1 || meshBinding.kind != dgf::AlodPropertyKind::MeshId ||
        positionBinding.kind != dgf::AlodPropertyKind::Position ||
        pos2dCompositeBinding.kind != dgf::AlodPropertyKind::Position2D ||
        pos2dBinding.kind != dgf::AlodPropertyKind::Position2DProxy ||
        eulerBinding.kind != dgf::AlodPropertyKind::Euler ||
        eulerOrderBinding.kind != dgf::AlodPropertyKind::EulerRotationOrder ||
        quatBinding.kind != dgf::AlodPropertyKind::Quaternion ||
        scaleBinding.kind != dgf::AlodPropertyKind::Scale ||
        markerBinding.kind != dgf::AlodPropertyKind::Marker ||
        hflipBinding.kind != dgf::AlodPropertyKind::HFlip ||
        vflipBinding.kind != dgf::AlodPropertyKind::VFlip ||
        dgf::alodPropertyComponentCount(positionBinding.kind) != 3 ||
        dgf::alodPropertyComponentCount(pos2dCompositeBinding.kind) != 2 ||
        dgf::alodPropertyComponentCount(pos2dBinding.kind) != 1 ||
        dgf::alodPropertyComponentCount(eulerBinding.kind) != 3 ||
        dgf::alodPropertyComponentCount(eulerOrderBinding.kind) != 1 ||
        dgf::alodPropertyComponentCount(quatBinding.kind) != 4 ||
        dgf::alodPropertyComponentCount(scaleBinding.kind) != 3 ||
        dgf::alodPropertyComponentCount(markerBinding.kind) != 1 ||
        dgf::alodPropertyComponentCount(hflipBinding.kind) != 1 ||
        dgf::alodPropertyComponentCount(vflipBinding.kind) != 1 ||
        dgf::alodPropertyZeroClears(parentBinding.kind) ||
        !dgf::alodPropertyZeroClears(textureBinding.kind) ||
        !dgf::alodPropertyZeroClears(meshBinding.kind) ||
        !dgf::alodPropertyIsReadOnly(dgf::AlodPropertyKind::WorldPosition) ||
        dgf::alodPropertyIsReadOnly(positionBinding.kind) ||
        dgf::parseAlodFourBytePropertyValue(resource.data(), resource.size(), 0x40) != 0xaa) {
        throw std::runtime_error("ALOD generic property semantic mapping mismatch");
    }
    const auto positionShape = dgf::alodPropertyValueShape(positionBinding.kind);
    const auto pos2dShape = dgf::alodPropertyValueShape(pos2dCompositeBinding.kind);
    const auto pos2dProxyShape = dgf::alodPropertyValueShape(pos2dBinding.kind);
    const auto eulerShape = dgf::alodPropertyValueShape(eulerBinding.kind);
    const auto eulerOrderShape = dgf::alodPropertyValueShape(eulerOrderBinding.kind);
    const auto markerShape = dgf::alodPropertyValueShape(markerBinding.kind);
    const auto quatShape = dgf::alodPropertyValueShape(quatBinding.kind);
    const auto hflipShape = dgf::alodPropertyValueShape(hflipBinding.kind);
    const auto vflipShape = dgf::alodPropertyValueShape(vflipBinding.kind);
    const auto matrixShape = dgf::alodPropertyValueShape(
        dgf::AlodPropertyKind::LocalMatrix);
    if (positionShape.nativeValueType != 9 || positionShape.valueBytes != 12 ||
        positionShape.componentCount != 3 || positionShape.opaque ||
        pos2dShape.nativeValueType != 7 || pos2dShape.valueBytes != 8 ||
        pos2dShape.componentCount != 2 || pos2dProxyShape.nativeValueType != 0x25 ||
        pos2dProxyShape.valueBytes != 4 || pos2dProxyShape.componentCount != 1 ||
        eulerShape.nativeValueType != 0x11 || eulerShape.valueBytes != 12 ||
        eulerOrderShape.nativeValueType != 0 || eulerOrderShape.valueBytes != 1 ||
        eulerOrderShape.componentCount != 1 || eulerOrderShape.opaque ||
        markerShape.nativeValueType != 0 || markerShape.valueBytes != 2 ||
        markerShape.componentCount != 1 || markerShape.opaque ||
        hflipShape.nativeValueType != 0 || hflipShape.valueBytes != 1 ||
        hflipShape.componentCount != 1 || hflipShape.opaque ||
        vflipShape.nativeValueType != 0 || vflipShape.valueBytes != 1 ||
        vflipShape.componentCount != 1 || vflipShape.opaque ||
        quatShape.nativeValueType != 10 || quatShape.valueBytes != 16 ||
        matrixShape.nativeValueType != 0x15 || matrixShape.valueBytes != 64) {
        throw std::runtime_error("ALOD generic property value shape mismatch");
    }
    dgf::AlodMaterialStateWord materialState{0xa5000000u};
    materialState.setAlphaTestRef(0x7f);
    materialState.setAlphaTestEnable(true);
    materialState.setStencilTestEnable(true);
    materialState.setColorWriteEnable(true);
    materialState.setZWriteEnable(true);
    materialState.setZTestEnable(true);
    materialState.setColorOperation(2);
    materialState.setCullMode(2);
    materialState.setStencilWriteEnable(true);
    materialState.setBlendMode(5);
    if (materialState.alphaTestRef() != 0x7f || !materialState.alphaTestEnable() ||
        !materialState.stencilTestEnable() || !materialState.colorWriteEnable() ||
        !materialState.zWriteEnable() || !materialState.zTestEnable() ||
        materialState.colorOperation() != 2 || materialState.cullMode() != 2 ||
        !materialState.stencilWriteEnable() || materialState.blendMode() != 5 ||
        (materialState.raw & 0x00004000u) == 0) {
        throw std::runtime_error("ALMaterial render-state bitfield mismatch");
    }
    materialState.setAlphaTestEnable(false);
    materialState.setStencilTestEnable(false);
    materialState.setColorWriteEnable(false);
    materialState.setZWriteEnable(false);
    materialState.setZTestEnable(false);
    materialState.setStencilWriteEnable(false);
    if (materialState.alphaTestEnable() || materialState.stencilTestEnable() ||
        materialState.colorWriteEnable() || materialState.zWriteEnable() ||
        materialState.zTestEnable() ||
        materialState.stencilWriteEnable() || materialState.alphaTestRef() != 0x7f ||
        materialState.colorOperation() != 2 || materialState.cullMode() != 2 ||
        materialState.blendMode() != 5) {
        throw std::runtime_error("ALMaterial render-state bitfield clear mismatch");
    }
    dgf::AlodDrawStateWord drawState;
    drawState.setParentColorLink(true);
    if (!drawState.parentColorLink() || drawState.raw != 0x2000) {
        throw std::runtime_error("ALDraw parent-color-link state mismatch");
    }
    drawState.setParentColorLink(false);
    if (drawState.parentColorLink()) {
        throw std::runtime_error("ALDraw parent-color-link clear mismatch");
    }
    printf("[PASS] ALMaterial render-state word preserves alpha/stencil/color/blend bit ranges\n");
    const std::vector<uint8_t> scalarValues = {5, 0x34, 0x12};
    if (dgf::parseAlodEulerRotationOrderPropertyValue(
            scalarValues.data(), scalarValues.size(), 0) != 5 ||
        dgf::parseAlodMarkerPropertyValue(scalarValues.data(), scalarValues.size(), 1) !=
            0x1234) {
        throw std::runtime_error("ALOD scalar property value mismatch");
    }
    const float directPosition[] = {1.25f, -2.5f, 3.75f};
    const float directQuaternion[] = {0.0f, 0.5f, 0.5f, 1.0f};
    std::vector<uint8_t> directValues(sizeof(directPosition) + sizeof(directQuaternion));
    std::memcpy(directValues.data(), directPosition, sizeof(directPosition));
    std::memcpy(directValues.data() + sizeof(directPosition), directQuaternion,
                sizeof(directQuaternion));
    const auto positionValues = dgf::parseAlodDirectFloatPropertyValue(
        directValues.data(), directValues.size(), 0, dgf::AlodPropertyKind::Position);
    const auto quaternionValues = dgf::parseAlodDirectFloatPropertyValue(
        directValues.data(), directValues.size(), sizeof(directPosition),
        dgf::AlodPropertyKind::Quaternion);
    if (positionValues.size() != 3 || positionValues[0] != 1.25f ||
        positionValues[1] != -2.5f || positionValues[2] != 3.75f ||
        quaternionValues.size() != 4 || quaternionValues[1] != 0.5f ||
        quaternionValues[3] != 1.0f ||
        dgf::alodPropertyUsesDirectFloatArray(dgf::AlodPropertyKind::Euler) ||
        dgf::alodPropertyUsesDirectFloatArray(dgf::AlodPropertyKind::Rotation) ||
        dgf::alodPropertyUsesDirectFloatArray(dgf::AlodPropertyKind::LocalMatrix)) {
        throw std::runtime_error("ALOD direct float property value mismatch");
    }
    printf("[PASS] ALOD direct vector property values preserve native float-array layouts\n");
    const uint16_t anspValue00 = 0x1234;
    const uint32_t anspRawValue02 = 0x89abcdef;
    const std::array<uint8_t, 3> anspTail = {0x7a, 0x7b, 0x7c};
    std::vector<uint8_t> anspPayload(7 + anspTail.size(), 0);
    std::memcpy(anspPayload.data(), &anspValue00, sizeof(anspValue00));
    std::memcpy(anspPayload.data() + 2, &anspRawValue02, sizeof(anspRawValue02));
    anspPayload[6] = 1;
    std::memcpy(anspPayload.data() + 7, anspTail.data(), anspTail.size());
    const auto ansp = dgf::parseAlodAnspHandlerPayload(
        anspPayload.data(), anspPayload.size());
    if (ansp.value00 != anspValue00 || ansp.rawValue02 != anspRawValue02 ||
        !ansp.value06 || ansp.opaqueTail.size() != anspTail.size() ||
        ansp.opaqueTail[0] != anspTail[0] || ansp.opaqueTail[2] != anspTail[2]) {
        throw std::runtime_error("ALOD ANSP handler payload parse mismatch");
    }
    printf("[PASS] ALOD ANSP handler payload preserves native 7-byte contract and tail\n");
    const uint16_t fodsLength = 0x3456;
    const std::array<uint8_t, 2> fodsTail = {0xa1, 0xa2};
    std::vector<uint8_t> fodsPayload(sizeof(fodsLength) + fodsTail.size(), 0);
    std::memcpy(fodsPayload.data(), &fodsLength, sizeof(fodsLength));
    std::memcpy(fodsPayload.data() + sizeof(fodsLength), fodsTail.data(), fodsTail.size());
    const auto fods = dgf::parseAlodFodsHandlerPayload(
        fodsPayload.data(), fodsPayload.size());
    if (fods.length != fodsLength || fods.opaqueTail.size() != fodsTail.size() ||
        fods.opaqueTail[0] != fodsTail[0] || fods.opaqueTail[1] != fodsTail[1]) {
        throw std::runtime_error("ALOD FODS handler payload parse mismatch");
    }
    printf("[PASS] ALOD FODS handler payload preserves native length contract and tail\n");
    const std::array<uint8_t, 8> ipctBinding =
        {0x01, 0x02, 0x03, 0x04, 0x11, 0x12, 0x13, 0x14};
    const uint16_t ipctType = 0x3456;
    const std::array<uint8_t, 4> ipctValue1 = {0xa1, 0xa2, 0xa3, 0xa4};
    const std::array<uint8_t, 4> ipctValue2 = {0xb1, 0xb2, 0xb3, 0xb4};
    const uint16_t ipctLength = 0x789a;
    const std::array<uint8_t, 3> ipctTail = {0xc1, 0xc2, 0xc3};
    std::vector<uint8_t> ipctPayload(15 + 2 * ipctValue1.size() + ipctTail.size(), 0);
    std::memcpy(ipctPayload.data(), ipctBinding.data(), ipctBinding.size());
    std::memcpy(ipctPayload.data() + 8, &ipctType, sizeof(ipctType));
    std::memcpy(ipctPayload.data() + 10, ipctValue1.data(), ipctValue1.size());
    std::memcpy(ipctPayload.data() + 10 + ipctValue1.size(),
                ipctValue2.data(), ipctValue2.size());
    const size_t ipctOptionsOffset = 10 + 2 * ipctValue1.size();
    std::memcpy(ipctPayload.data() + ipctOptionsOffset, &ipctLength,
                sizeof(ipctLength));
    ipctPayload[ipctOptionsOffset + 2] = 1;
    ipctPayload[ipctOptionsOffset + 3] = 0;
    ipctPayload[ipctOptionsOffset + 4] = 1;
    std::memcpy(ipctPayload.data() + 15 + 2 * ipctValue1.size(),
                ipctTail.data(), ipctTail.size());
    const auto ipct = dgf::parseAlodIpctHandlerPayload(
        ipctPayload.data(), ipctPayload.size(), 3);
    if (ipct.canonicalSourceBinding.size() != ipctBinding.size() ||
        ipct.canonicalSourceBinding[0] != ipctBinding[0] ||
        ipct.canonicalSourceBinding[7] != ipctBinding[7] ||
        ipct.alignedValueSize != 4 || ipct.ipType != ipctType ||
        ipct.value1.size() != ipctValue1.size() || ipct.value1[3] != ipctValue1[3] ||
        ipct.value2[0] != ipctValue2[0] || ipct.length != ipctLength ||
        !ipct.half || ipct.oneShot || !ipct.setBaseControllerFlag ||
        ipct.opaqueTail.size() != ipctTail.size() || ipct.opaqueTail[2] != ipctTail[2]) {
        throw std::runtime_error("ALOD IPCT handler payload parse mismatch");
    }
    printf("[PASS] ALOD IPCT handler payload preserves dynamic values/options and tail\n");
    const std::array<uint8_t, 16> mladBindings = {
        0x01, 0x02, 0x03, 0x04, 0x11, 0x12, 0x13, 0x14,
        0x21, 0x22, 0x23, 0x24, 0x31, 0x32, 0x33, 0x34};
    const std::array<uint8_t, 3> mladMultiplier = {0xa1, 0xa2, 0xa3};
    const std::array<uint8_t, 3> mladAddend = {0xb1, 0xb2, 0xb3};
    const std::array<uint8_t, 2> mladTail = {0xc1, 0xc2};
    std::vector<uint8_t> mladPayload(16 + 2 * mladMultiplier.size() + mladTail.size(), 0);
    std::memcpy(mladPayload.data(), mladBindings.data(), mladBindings.size());
    std::memcpy(mladPayload.data() + 16, mladMultiplier.data(), mladMultiplier.size());
    std::memcpy(mladPayload.data() + 16 + mladMultiplier.size(),
                mladAddend.data(), mladAddend.size());
    std::memcpy(mladPayload.data() + 16 + 2 * mladMultiplier.size(),
                mladTail.data(), mladTail.size());
    const auto mlad = dgf::parseAlodMladHandlerPayload(
        mladPayload.data(), mladPayload.size(), mladMultiplier.size());
    if (mlad.canonicalPropertyBindings.size() != mladBindings.size() ||
        mlad.canonicalPropertyBindings[0] != mladBindings[0] ||
        mlad.canonicalPropertyBindings[15] != mladBindings[15] ||
        mlad.sourceValueSize != 3 || mlad.alignedStorageSize != 4 ||
        mlad.multiplier.size() != mladMultiplier.size() ||
        mlad.multiplier[2] != mladMultiplier[2] ||
        mlad.addend[0] != mladAddend[0] || mlad.addend[2] != mladAddend[2] ||
        mlad.opaqueTail.size() != mladTail.size() || mlad.opaqueTail[1] != mladTail[1]) {
        throw std::runtime_error("ALOD MLAD handler payload parse mismatch");
    }
    printf("[PASS] ALOD MLAD handler payload preserves unaligned source-sized blocks and tail\n");
    const std::array<uint16_t, 4> aodsRect = {10, 20, 300, 400};
    const std::array<uint8_t, 2> aodsTail = {0xb1, 0xb2};
    std::vector<uint8_t> aodsPayload(9 + aodsTail.size(), 0);
    for (size_t i = 0; i < aodsRect.size(); ++i) {
        std::memcpy(aodsPayload.data() + i * sizeof(uint16_t), &aodsRect[i],
                    sizeof(uint16_t));
    }
    aodsPayload[8] = 1;
    std::memcpy(aodsPayload.data() + 9, aodsTail.data(), aodsTail.size());
    const auto aods = dgf::parseAlodAodsHandlerPayload(
        aodsPayload.data(), aodsPayload.size());
    if (aods.rect[0] != aodsRect[0] || aods.rect[3] != aodsRect[3] ||
        !aods.areaOverDestroy || aods.opaqueTail.size() != aodsTail.size() ||
        aods.opaqueTail[0] != aodsTail[0] || aods.opaqueTail[1] != aodsTail[1]) {
        throw std::runtime_error("ALOD AODS handler payload parse mismatch");
    }
    printf("[PASS] ALOD AODS handler payload preserves rectangle/bool contract and tail\n");
    const uint16_t pmv8PadDeviceId = 0x2345;
    const float pmv8Speed = 1.25f;
    const std::array<int16_t, 4> pmv8Rect = {-10, 20, 300, -400};
    const std::array<uint8_t, 2> pmv8Tail = {0xc1, 0xc2};
    std::vector<uint8_t> pmv8Payload(15 + pmv8Tail.size(), 0);
    std::memcpy(pmv8Payload.data(), &pmv8PadDeviceId, sizeof(pmv8PadDeviceId));
    std::memcpy(pmv8Payload.data() + 2, &pmv8Speed, sizeof(pmv8Speed));
    for (size_t i = 0; i < pmv8Rect.size(); ++i) {
        std::memcpy(pmv8Payload.data() + 6 + i * sizeof(int16_t), &pmv8Rect[i],
                    sizeof(int16_t));
    }
    pmv8Payload[14] = 1;
    std::memcpy(pmv8Payload.data() + 15, pmv8Tail.data(), pmv8Tail.size());
    const auto pmv8 = dgf::parseAlodPmv8HandlerPayload(
        pmv8Payload.data(), pmv8Payload.size());
    if (pmv8.padDeviceId != pmv8PadDeviceId || pmv8.speed != pmv8Speed ||
        pmv8.rect[0] != pmv8Rect[0] || pmv8.rect[3] != pmv8Rect[3] ||
        !pmv8.moveEnabled || pmv8.opaqueTail.size() != pmv8Tail.size() ||
        pmv8.opaqueTail[0] != pmv8Tail[0] || pmv8.opaqueTail[1] != pmv8Tail[1]) {
        throw std::runtime_error("ALOD PMV8 handler payload parse mismatch");
    }
    printf("[PASS] ALOD PMV8 handler payload preserves device/speed/rect/bool contract and tail\n");
    const uint32_t tablToken = 0x12345678;
    const std::string tablName = "Rate";
    const std::array<uint8_t, 2> tablTail = {0xd1, 0xd2};
    std::vector<uint8_t> tablPayload(4 + tablName.size() + 1 + tablTail.size(), 0);
    std::memcpy(tablPayload.data(), &tablToken, sizeof(tablToken));
    std::memcpy(tablPayload.data() + 4, tablName.data(), tablName.size());
    std::memcpy(tablPayload.data() + 4 + tablName.size() + 1,
                tablTail.data(), tablTail.size());
    const auto tabl = dgf::parseAlodTablHandlerPayload(
        tablPayload.data(), tablPayload.size());
    if (tabl.tableToken != tablToken || tabl.propertyName != tablName ||
        tabl.usesRecordPropertyBind() || tabl.baseResourceId() != 0x345678u ||
        tabl.recordResourceId() != 0x49345678u ||
        tabl.opaqueTail.size() != tablTail.size() || tabl.opaqueTail[0] != tablTail[0] ||
        tabl.opaqueTail[1] != tablTail[1]) {
        throw std::runtime_error("ALOD TABL handler payload parse mismatch");
    }
    const uint32_t tablRecordToken = 0x49123456;
    std::memcpy(tablPayload.data(), &tablRecordToken, sizeof(tablRecordToken));
    const auto tablRecord = dgf::parseAlodTablHandlerPayload(
        tablPayload.data(), tablPayload.size());
    if (!tablRecord.usesRecordPropertyBind() || tablRecord.baseResourceId() != 0x123456u ||
        tablRecord.recordResourceId() != tablRecordToken) {
        throw std::runtime_error("ALOD TABL record-property branch mismatch");
    }
    printf("[PASS] ALOD TABL handler payload preserves token/name branch and tail\n");
    const auto controllers = dgf::parseAlodV2ControllerRecords(
        resource.data(), resource.size(), 0x20);
    if (controllers.size() != 1 || controllers[0].typeId != controllerType ||
        controllers[0].propertyRefs.size() != 1 ||
        controllers[0].propertyRefs[0].nodeId != referencedNode ||
        controllers[0].propertyRefs[0].propertyIndex != referencedProperty ||
        controllers[0].authoredTail.size() != 1 || controllers[0].authoredTail[0] != 0xee) {
        throw std::runtime_error("ALOD controller record parse mismatch");
    }
    const auto collisions = dgf::parseAlodV2CollisionRecords(
        resource.data(), resource.size(), 0x20);
    const auto* controllerEntry = dgf::findAlodControllerType(0x44414c4du);
    const auto* collisionEntry = dgf::findAlodCollisionType(collisionType);
    if (collisions.size() != 1 || collisions[0].typeId != collisionType ||
        collisions[0].recordOffset != 0x60 || collisionEntry == nullptr ||
        std::string(collisionEntry->name) != "AL2DCircleCollisionImp" ||
        sizeof(dgf::kAlodControllerRegistry) / sizeof(dgf::kAlodControllerRegistry[0]) != 23 ||
        controllerEntry == nullptr || std::string(controllerEntry->name) != "ALMulAddPropControllerImp" ||
        dgf::findAlodControllerType(0xffffffffu) != nullptr ||
        dgf::findAlodCollisionType(0xffffffffu) != nullptr) {
        throw std::runtime_error("ALOD collision registry/record parse mismatch");
    }
    std::array<uint8_t, 4> pos2dProxyBytes{};
    const int16_t pos2dX = -123;
    const int16_t pos2dY = 456;
    std::memcpy(pos2dProxyBytes.data(), &pos2dX, sizeof(pos2dX));
    std::memcpy(pos2dProxyBytes.data() + sizeof(pos2dX), &pos2dY, sizeof(pos2dY));
    const auto pos2dProxy = dgf::parseAlodNode2DPosPropertyValue(
        pos2dProxyBytes.data(), pos2dProxyBytes.size(), 0);
    if (pos2dProxy.x != pos2dX || pos2dProxy.y != pos2dY) {
        throw std::runtime_error("ALOD 2DPos proxy value parse mismatch");
    }
    std::vector<float> localMatrix(16);
    for (size_t i = 0; i < localMatrix.size(); ++i) {
        localMatrix[i] = static_cast<float>(i) + 0.25f;
    }
    const auto localMatrixParsed = dgf::parseAlodLocalMatrixPropertyValue(
        reinterpret_cast<const uint8_t*>(localMatrix.data()),
        localMatrix.size() * sizeof(float), 0);
    if (localMatrixParsed.size() != localMatrix.size() ||
        localMatrixParsed.front() != localMatrix.front() ||
        localMatrixParsed.back() != localMatrix.back()) {
        throw std::runtime_error("ALOD LocalMatrix value parse mismatch");
    }
    const int32_t rotationValue = -0x123456;
    std::array<uint8_t, sizeof(rotationValue)> rotationBytes{};
    std::memcpy(rotationBytes.data(), &rotationValue, sizeof(rotationValue));
    if (dgf::parseAlodRotationPropertyValue(rotationBytes.data(), rotationBytes.size(), 0) !=
        rotationValue) {
        throw std::runtime_error("ALOD Rot value parse mismatch");
    }
    if (dgf::alodRotationRawFromDegrees(90.0f) != 16384 ||
        dgf::alodRotationRawFromDegrees(-45.0f) != -8192 ||
        dgf::alodRotationDegreesFromRaw(16384) != 90.0f ||
        dgf::alodRotationDisplayDegreesFromRaw(-8192) != -45.0f) {
        throw std::runtime_error("ALOD Rot degree conversion mismatch");
    }
    printf("[PASS] ALOD 2DPos proxy and LocalMatrix values preserve native copy widths\n");
    printf("[PASS] ALOD Rot preserves native raw value and fixed-degree conversion\n");
    printf("[PASS] ALOD node property refs preserve parallel indices and aligned value offsets\n");
    printf("[PASS] ALOD generic properties classify four-byte IDs and zero-clear policy\n");
    printf("[PASS] ALOD controller records preserve type, 6-byte refs, and variable tail\n");
    printf("[PASS] ALOD controller registry maps all 23 built-in type IDs\n");
    printf("[PASS] ALOD collision records preserve type IDs and registry FourCC mapping\n");
}

static void test_amt_stream_directory() {
    std::vector<uint8_t> stream(0x90, 0);
    stream[4] = 2; // legacy count widths
    stream[6] = 1; // prefix offset count
    stream[7] = 2; // motion header count
    stream[8] = 2; // property-name count
    const uint32_t offsets[] = {0x40, 0x50, 0x60};
    std::memcpy(stream.data() + 0x0c, offsets, sizeof(offsets));
    const uint16_t propertyOffsets[] = {0x70, 0x80};
    std::memcpy(stream.data() + 0x18, propertyOffsets, sizeof(propertyOffsets));
    std::memcpy(stream.data() + 0x70, "Position", 9);
    std::memcpy(stream.data() + 0x80, "NoteTrack", 10);

    const auto directory = dgf::parseAmtStreamDirectory(stream.data(), stream.size());
    if (directory.version != 2 || directory.prefixOffsetCount != 1 ||
        directory.motionHeaderCount != 2 || directory.propertyNameCount != 2 ||
        directory.motionHeaderOffsets.size() != 2 || directory.motionHeaderOffsets[0] != 0x50 ||
        directory.motionHeaderOffsets[1] != 0x60 || directory.propertyNameOffsets.size() != 2 ||
        dgf::parseAmtPropertyName(stream.data(), stream.size(), directory.propertyNameOffsets[0]) !=
            "Position" ||
        dgf::parseAmtPropertyName(stream.data(), stream.size(), directory.propertyNameOffsets[1]) !=
            "NoteTrack") {
        throw std::runtime_error("AMT stream directory parse mismatch");
    }

    std::vector<uint8_t> wide(0x460, 0);
    wide[4] = 3; // wide prefix count, byte motion-header count
    const uint16_t widePrefixCount = 0x0101;
    std::memcpy(wide.data() + 6, &widePrefixCount, sizeof(widePrefixCount));
    wide[8] = 0;
    wide[9] = 1;
    const uint32_t wideHeaderOffset = 0x440;
    std::memcpy(wide.data() + 0x0c + 0x0101 * 4, &wideHeaderOffset,
                sizeof(wideHeaderOffset));
    const auto wideDirectory = dgf::parseAmtStreamDirectory(wide.data(), wide.size());
    if (wideDirectory.prefixOffsetCount != widePrefixCount ||
        wideDirectory.motionHeaderCount != 1 || wideDirectory.motionHeaderOffsets[0] != 0x440) {
        throw std::runtime_error("AMT wide stream directory parse mismatch");
    }
    printf("[PASS] AMT stream directory preserves versioned counts and relative name/header offsets\n");
}

static void test_amt_static_control_block() {
    std::vector<uint8_t> block(0x50, 0);
    auto put16 = [&](size_t offset, uint16_t value) {
        std::memcpy(block.data() + offset, &value, sizeof(value));
    };
    const size_t blockOffset = 0x10;
    block[blockOffset] = 2;       // value-offset entries
    block[blockOffset + 1] = 3;   // property-index bytes
    block[blockOffset + 2] = 7;
    block[blockOffset + 3] = 8;
    block[blockOffset + 4] = 9;
    // 2 + (2 + 3) bytes, rounded to the next even halfword: table = 0x18.
    put16(0x18, 0x20);
    put16(0x1a, 0x24);
    put16(0x30, 0xaaaa);
    put16(0x34, 0xbbbb);

    const auto parsed = dgf::parseAmtStaticControlBlock(block.data(), block.size(), blockOffset);
    if (parsed.offset != blockOffset || parsed.valueCount != 2 || parsed.propertyCount != 3 ||
        parsed.valueOffsetTable != 0x18 || parsed.propertyIndices.size() != 3 ||
        parsed.propertyIndices[0] != 7 || parsed.propertyIndices[2] != 9 ||
        parsed.valueOffsetTokens[0] != 0x20 || parsed.valueOffsetTokens[1] != 0x24 ||
        parsed.valueOffsets[0] != 0x30 || parsed.valueOffsets[1] != 0x34) {
        throw std::runtime_error("AMT static-control block parse mismatch");
    }
    printf("[PASS] AMT static-control block preserves property bytes and aligned value offsets\n");
}

static void test_amt_static_control_directory() {
    std::vector<uint8_t> header(0x70, 0);
    auto put16 = [&](size_t offset, uint16_t value) {
        std::memcpy(header.data() + offset, &value, sizeof(value));
    };
    const size_t headerOffset = 0x10;
    // Header + 0x40 - 0x20 = 0x30; legacy entries are direct tokens.
    put16(headerOffset + 0x08, 0x40);
    put16(headerOffset + 0x0a, 0x50);
    const auto legacy = dgf::parseAmtStaticControlDirectory(
        header.data(), header.size(), headerOffset, 1, 2);
    if (legacy.relativeTokens.size() != 2 || legacy.blockOffsets[0] != 0x30 ||
        legacy.blockOffsets[1] != 0x40) {
        throw std::runtime_error("AMT legacy static-control directory mismatch");
    }

    // Version 2+ accumulates preceding tokens before applying the -0x20 bias.
    put16(headerOffset + 0x08, 0x40);
    put16(headerOffset + 0x0a, 0x10);
    const auto modern = dgf::parseAmtStaticControlDirectory(
        header.data(), header.size(), headerOffset, 2, 2);
    if (modern.blockOffsets.size() != 2 || modern.blockOffsets[0] != 0x30 ||
        modern.blockOffsets[1] != 0x40) {
        throw std::runtime_error("AMT modern static-control directory mismatch");
    }
    printf("[PASS] AMT static-control directory resolves legacy and cumulative token forms\n");
}

static void test_amt_runtime_property_descriptor() {
    std::vector<uint8_t> image(0x40, 0);
    const size_t offset = 0x08;
    const uint32_t motionDataBase = 0x11223344;
    const uint32_t callback = 0x271d09;
    const uint32_t propertySet = 0x55667788;
    const uint32_t property = 0x99aabbcc;
    std::memcpy(image.data() + offset + 0x00, &motionDataBase, sizeof(motionDataBase));
    std::memcpy(image.data() + offset + 0x04, &callback, sizeof(callback));
    std::memcpy(image.data() + offset + 0x08, &propertySet, sizeof(propertySet));
    std::memcpy(image.data() + offset + 0x0c, &property, sizeof(property));
    image[offset + 0x10] = 0x10;
    image[offset + 0x11] = 0x11;
    image[offset + 0x12] = 1;
    image[offset + 0x13] = 0x13;

    const auto parsed = dgf::parseAmtRuntimePropertyDescriptor(image.data(), image.size(), offset);
    if (parsed.offset != offset || parsed.motionDataBase != motionDataBase ||
        parsed.interpolationCallback != callback || parsed.propertySet != propertySet ||
        parsed.property != property || parsed.unknown10 != 0x10 || parsed.unknown11 != 0x11 ||
        parsed.aliasMatching != 1 || parsed.unknown13 != 0x13 ||
        parsed.raw[0x12] != 1) {
        throw std::runtime_error("AMT runtime property descriptor parse mismatch");
    }
    printf("[PASS] AMT runtime property descriptor preserves fields and opaque bytes\n");
}

static void test_amt_string_motion_track() {
    std::vector<uint8_t> track(0x50, 0);
    auto put16 = [&](size_t offset, uint16_t value) {
        std::memcpy(track.data() + offset, &value, sizeof(value));
    };
    put16(0x00, 0);
    put16(0x02, 0x10);  // value at record 0 + 0x20
    put16(0x04, 12);
    put16(0x06, 0x16);  // value at record 1 + 0x2c
    std::memcpy(track.data() + 0x20, "Idle", 5);
    std::memcpy(track.data() + 0x30, "Run", 4);

    const auto parsed = dgf::parseAmtStringMotionTrack(track.data(), track.size(), 2);
    if (parsed.records.size() != 2 || parsed.records[0].threshold != 0 ||
        parsed.records[0].valueOffset != 0x20 || parsed.records[1].threshold != 12 ||
        parsed.records[1].valueOffset != 0x30 ||
        dgf::parseAmtPropertyName(track.data(), track.size(), parsed.records[0].valueOffset) !=
            "Idle" ||
        dgf::parseAmtPropertyName(track.data(), track.size(), parsed.records[1].valueOffset) !=
            "Run") {
        throw std::runtime_error("AMT string-motion track parse mismatch");
    }
    printf("[PASS] AMT string-motion track preserves ordered thresholds and value offsets\n");
}

static void test_amt_property_keyframes() {
    std::vector<uint8_t> keyframes(0x20, 0);
    auto put16 = [&](size_t offset, uint16_t value) {
        std::memcpy(keyframes.data() + offset, &value, sizeof(value));
    };
    // valueSize=3 is padded to 4, so each record is threshold + 4 value bytes = 6 bytes.
    put16(0x00, 5);
    keyframes[0x02] = 1;
    keyframes[0x03] = 2;
    keyframes[0x04] = 3;
    keyframes[0x05] = 0xee;  // preserved alignment byte
    put16(0x06, 20);
    keyframes[0x08] = 4;
    keyframes[0x09] = 5;
    keyframes[0x0a] = 6;
    keyframes[0x0b] = 0xdd;

    const auto parsed = dgf::parseAmtPropertyKeyframes(keyframes.data(), keyframes.size(), 3, 2);
    if (parsed.valueSize != 3 || parsed.paddedValueSize != 4 || parsed.recordStride != 6 ||
        parsed.records.size() != 2 || parsed.records[0].threshold != 5 ||
        parsed.records[0].valueOffset != 2 || parsed.records[0].valueBytes[2] != 3 ||
        parsed.records[0].valueBytes[3] != 0xee || parsed.records[1].threshold != 20 ||
        parsed.records[1].valueBytes[0] != 4 || parsed.records[1].valueBytes[3] != 0xdd) {
        throw std::runtime_error("AMT property keyframe parse mismatch");
    }
    printf("[PASS] AMT property keyframes preserve padded values and derived stride\n");
}

static void test_amt_marker_table() {
    std::vector<uint8_t> markers(0x20, 0);
    auto put16 = [&](size_t offset, uint16_t value) {
        std::memcpy(markers.data() + offset, &value, sizeof(value));
    };
    put16(0x00, 0);
    put16(0x02, 0x0123);
    put16(0x04, 0x0040);
    put16(0x06, 0xff40);
    put16(0x08, 0x0080);
    put16(0x0a, 0xff8a);
    put16(0x0c, 0xffff);

    const auto parsed = dgf::parseAmtMarkerTable(markers.data(), markers.size());
    if (parsed.records.size() != 3 || parsed.terminatorOffset != 0x0c ||
        parsed.records[0].offset != 0 || parsed.records[0].threshold != 0 ||
        parsed.records[0].markerId != 0x0123 || parsed.records[1].threshold != 0x0040 ||
        parsed.records[1].markerId != 0xff40 ||
        parsed.records[1].dispatchKind() != dgf::AmtMarkerDispatchKind::SetNode ||
        parsed.records[2].threshold != 0x0080 || parsed.records[2].markerId != 0xff8a ||
        parsed.records[2].dispatchKind() != dgf::AmtMarkerDispatchKind::JumpMarker ||
        parsed.records[0].dispatchKind() != dgf::AmtMarkerDispatchKind::Normal) {
        throw std::runtime_error("AMT marker table parse mismatch");
    }
    printf("[PASS] AMT marker table preserves threshold/ID records, dispatch classes, and terminator\n");
}

static void test_amt_note_track() {
    std::vector<uint8_t> track(0x90, 0);
    auto put16 = [&](size_t offset, uint16_t value) {
        std::memcpy(track.data() + offset, &value, sizeof(value));
    };

    // Threshold directory: two records, followed by the runtime terminator.
    put16(0x00, 10);
    put16(0x02, 0x10);  // record 0 count area at 0x20
    put16(0x04, 20);
    put16(0x06, 0x2e);  // record 1 count area at 0x60, relative to 0x04
    put16(0x08, 0xffff);

    // Record 0: two payloads at 0x30 and 0x40.
    put16(0x20, 2);
    put16(0x22, 8);
    put16(0x24, 16);
    put16(0x30, 7);  // definition-specific leading value
    put16(0x32, 2);  // dispatch table at payload + 2 halfwords (0x34)
    put16(0x34, 1);  // one callback
    put16(0x36, 4);  // callback payload at 0x3c
    put16(0x3c, 0x1234);
    put16(0x40, 9);
    put16(0x42, 2);
    put16(0x44, 0);  // no callbacks

    // Record 1: one payload at 0x70, with an empty callback table.
    put16(0x60, 1);
    put16(0x62, 8);
    put16(0x70, 11);
    put16(0x72, 2);
    put16(0x74, 0);

    const auto parsed = dgf::parseAmtNoteTrack(track.data(), track.size());
    if (parsed.records.size() != 2 || parsed.terminatorOffset != 0x08 ||
        parsed.records[0].threshold != 10 || parsed.records[0].noteCount != 2 ||
        parsed.records[0].payloads.size() != 2 ||
        parsed.records[0].payloads[0].leadingValue != 7 ||
        parsed.records[0].payloads[0].callbackCount != 1 ||
        parsed.records[0].payloads[0].callbackPayloadOffsets[0] != 0x3c ||
        parsed.records[0].payloads[1].leadingValue != 9 ||
        parsed.records[1].payloads.size() != 1 ||
        parsed.records[1].payloads[0].leadingValue != 11 ||
        parsed.records[1].payloads[0].callbackCount != 0) {
        throw std::runtime_error("AMT note-track parse mismatch");
    }
    printf("[PASS] AMT note track preserves threshold areas, payloads, and callback offsets\n");
}

int main(int argc, char** argv) {
    printf("=== Asset Loader Tests ===\n\n");

    test_pdb_pass_envelope();
    test_alar_descriptor_metadata();
    test_alig_header_layouts();
    test_txm_memory_sizes();
    test_ktx_v1_etc1();
    test_alms_versioned_layout();
    test_real_pdb_model_directory();
    test_alod_node_property_refs();
    test_amt_stream_directory();
    test_amt_static_control_block();
    test_amt_static_control_directory();
    test_amt_runtime_property_descriptor();
    test_amt_string_motion_track();
    test_amt_property_keyframes();
    test_amt_marker_table();
    test_amt_note_track();
    printf("\n");

    // ── Test 1: DAT container parsing on real map.dat files ──
    const char* mapFiles[] = {
        "Data/cddata/mapdata/yamanotea_d/map.dat",
        "Data/cddata/mapdata/chuoa_d/map.dat",
        "Data/cddata/mapdata/osakaa_n/map.dat",
    };
    const int expectedBaseStartRoute[] = {2, 2145, 508};
    const size_t expectedRouteCount[] = {1220, 2914, 742};

    for (size_t mapIndex = 0; mapIndex < sizeof(mapFiles) / sizeof(mapFiles[0]); ++mapIndex) {
        const auto mapFile = resolveGameDataPath(mapFiles[mapIndex]);
        auto data = readFile(mapFile.c_str());
        if (data.empty()) {
            printf("[SKIP] Could not read %s\n", mapFiles[mapIndex]);
            continue;
        }
        printf("[INFO] %s (%zu bytes)\n", mapFile.c_str(), data.size());

        // Decompress ALLZ
        auto decompressed = dgf::allzDecompress(data.data(), data.size());
        printf("[PASS] ALLZ decompressed: %zu → %zu bytes\n", data.size(), decompressed.size());

        // Parse DAT container
        auto container = dgf::parseDat(decompressed);
        printf("[PASS] DAT container: %u entries\n", container.entryCount);

        // Validate the logical entry [3]-[6] views against real map.dat data.
        // These were previously retained only as unidentified raw blobs.
        auto mapData = dgf::parseMapData(container);
        if (mapData.railModelTable.entries.empty() || mapData.pointPack.empty() ||
            mapData.mapHeads.empty() || mapData.eventTable.entries.empty()) {
            printf("[FAIL] typed map.dat entry [3]-[6] view is incomplete\n");
            return 1;
        }
        if (mapData.routeTable.baseStartRoute != expectedBaseStartRoute[mapIndex] ||
            mapData.routeTable.count != expectedRouteCount[mapIndex]) {
            printf("[FAIL] entry [0] route header/count: got base=%d count=%u, expected base=%d count=%zu\n",
                   mapData.routeTable.baseStartRoute, mapData.routeTable.count,
                   expectedBaseStartRoute[mapIndex], expectedRouteCount[mapIndex]);
            return 1;
        }
        for (const auto& block : mapData.railModelTable.blocks) {
            for (int lod = 0; lod < 4; ++lod) {
                if (block.lodModel[lod] != block.unconsumedDuplicateLodModel[lod] ||
                    block.bit12LodModel[lod] != block.unconsumedDuplicateBit12LodModel[lod]) {
            printf("[FAIL] RailModel duplicate groups differ in %s\n", mapFile.c_str());
                    return 1;
                }
            }
        }
        printf("[PASS] typed entries [3]-[6]: rail-model=%zu shorts, point-pack=%zu, "
               "map-head=%zu, event=%zu; entry [0] base=%d routes=%u\n",
               mapData.railModelTable.entries.size(), mapData.pointPack.size(),
               mapData.mapHeads.size(), mapData.eventTable.entries.size(),
               mapData.routeTable.baseStartRoute, mapData.routeTable.count);

        // Check each entry
        for (uint32_t i = 0; i < container.entryCount && i < container.entries.size(); ++i) {
            const auto& e = container.entries[i];
            bool nested = container.isNestedDat(i);
            bool compressed = container.isAllzCompressed(i);
            printf("  entry %u: offset=%u, size=%u, nested=%s, compressed=%s\n",
                   i, e.offset, e.size, nested ? "yes" : "no", compressed ? "yes" : "no");
        }
    }

    // ── Test 2: ALAR archive parsing on real .aar files ──
    const char* aarFiles[] = {
        "Data/BG.aar",
        "Data/Effect.aar",
    };

    for (auto& aarSuffix : aarFiles) {
        const auto aarFile = resolveGameDataPath(aarSuffix);
        auto data = readFile(aarFile.c_str());
        if (data.empty()) {
            printf("[SKIP] Could not read %s\n", aarSuffix);
            continue;
        }
        printf("[INFO] %s (%zu bytes)\n", aarFile.c_str(), data.size());

        // Check ALAR magic
        if (data.size() >= 4) {
            uint32_t magic;
            std::memcpy(&magic, data.data(), 4);
            if (magic == dgf::kAlarMagic) {
                uint8_t version = data[4];
                printf("[PASS] ALAR magic confirmed, version=%d\n", version);
                try {
                    auto entries = dgf::loadAlar(data.data(), data.size());
                    printf("[PASS] ALAR archive: %zu entries\n", entries.size());
                    for (size_t i = 0; i < entries.size() && i < 5; ++i) {
                        printf("  entry %zu: id=%u, offset=%u, size=%u, compressed=%s, name=\"%s\"\n",
                               i, entries[i].id, entries[i].offset, entries[i].compressedSize,
                               entries[i].isCompressed ? "yes" : "no", entries[i].name.c_str());
                    }
                    if (aarFile.find("/BG.aar") != std::string::npos) {
                        if (entries.size() != 2 || entries[0].id != 0x44500000 ||
                            entries[0].rangeCount != 1 || entries[0].entryFlags != 0x80 ||
                            entries[0].name != "bace_0.ams" || !entries[0].hasNameHash ||
                            entries[1].name != "bace.aod") {
                            printf("[FAIL] BG.aar native ALAR descriptor metadata mismatch\n");
                            return 1;
                        }
                        printf("[PASS] BG.aar descriptor names/ranges match native ALAR accessors\n");
                    }
                    if (entries.size() > 5) {
                        printf("  ... (%zu more entries)\n", entries.size() - 5);
                    }

                    // BG.aar contains a small raw ALOD v2 scene resource. Verify
                    // the variable node/property directory and its authored names.
                    if (aarFile.find("/BG.aar") == std::string::npos) {
                        continue;
                    }
                    for (const auto& entry : entries) {
                        if (entry.offset + 4 > data.size() ||
                            std::memcmp(data.data() + entry.offset, "ALOD", 4) != 0) {
                            continue;
                        }
                        auto alod = dgf::extractAlarEntry(data.data(), data.size(), entry);
                        auto directory = dgf::parseAlodV2Directory(alod.data(), alod.size());
                        if (directory.header.version != 2 || directory.nodeOffsets.size() != 2 ||
                            directory.propertyOffsets.size() != 3) {
                            printf("[FAIL] ALOD v2 directory shape is unexpected\n");
                            return 1;
                        }
                        const auto node0 = dgf::parseAlodV2NodeHeader(
                            alod.data(), alod.size(), directory.nodeOffsets[0]);
                        const auto node1 = dgf::parseAlodV2NodeHeader(
                            alod.data(), alod.size(), directory.nodeOffsets[1]);
                        if (node0.nodeId != 1 || node0.classId != 0x2020444e ||
                            node0.propertyRecordCount != 0 || node1.nodeId != 2 ||
                            node1.classId != 0x2020444d || node1.propertyRecordCount != 3) {
                            printf("[FAIL] ALOD node header alignment/counts are unexpected\n");
                            return 1;
                        }
                        const auto propertyRefs = dgf::parseAlodV2NodePropertyRefs(
                            alod.data(), alod.size(), directory.nodeOffsets[1]);
                        if (propertyRefs.size() != node1.propertyRecordCount) {
                            printf("[FAIL] ALOD node property reference count mismatch\n");
                            return 1;
                        }
                        for (const auto& ref : propertyRefs) {
                            if (ref.propertyIndex >= directory.propertyOffsets.size() ||
                                ref.valueOffset >= alod.size()) {
                                printf("[FAIL] ALOD node property reference is out of bounds\n");
                                return 1;
                            }
                        }
                        const char* expectedNames[] = {"ParentNodeID", "Texture0ID", "MeshID"};
                        for (size_t i = 0; i < 3; ++i) {
                            auto name = dgf::parseAlodV2PropertyName(
                                alod.data(), alod.size(), directory.propertyOffsets[i]);
                            if (name != expectedNames[i]) {
                                printf("[FAIL] ALOD property %zu: got %s, expected %s\n",
                                       i, name.c_str(), expectedNames[i]);
                                return 1;
                            }
                        }
                        printf("[PASS] ALOD v2 directory: nodes=%zu properties=%zu\n",
                               directory.nodeOffsets.size(), directory.propertyOffsets.size());
                    }
                } catch (const std::exception& e) {
                    printf("[FAIL] ALAR parse error: %s\n", e.what());
                }
            } else {
                printf("[INFO] Not an ALAR archive (magic=0x%08x)\n", magic);
            }
        }
    }

    // ── Test 3: ALSN sound loading on a real .asn file ──
    printf("\n[INFO] ALSN test: loading a real .asn asset...\n");
    {
        const std::string asnPath = resolveGameDataPath("Data/SeTrain07140.asn");
        if (asnPath.empty()) {
            printf("[SKIP] ALSN test: SeTrain07140.asn not found in Data directory\n");
        } else {
            const auto raw = readFile(asnPath.c_str());
            if (raw.size() < 32) {
                throw std::runtime_error("ALSN test: file too small");
            }
            const auto sound = dgf::loadAlsnCompressed(raw.data(), raw.size());
            // Real header: magic "ALSN", channel=1, bits=16, sampleRate=16000.
            char magicBytes[5] = {};
            std::memcpy(magicBytes, &sound.header.magic, 4);
            if (std::string(magicBytes) != "ALSN") {
                throw std::runtime_error("ALSN magic mismatch");
            }
            if (sound.channels() != 1 || sound.bitsPerSample() != 16) {
                throw std::runtime_error("ALSN header fields unexpected");
            }
            // rawDataOffset==0 in this real file means "right after the 32-byte
            // header" — verifies the offset-zero fix in alsn.h actually locates
            // the OggS payload instead of missing it.
            if (!sound.isOggVorbis) {
                throw std::runtime_error("ALSN: expected isOggVorbis=true for rawDataOffset==0 file");
            }
            printf("[PASS] ALSN real-asset load: magic=ALSN, mono 16-bit, "
                   "isOggVorbis=true (rawDataOffset==0 resolved to header end)\n");
        }
    }

    printf("\n=== Asset Loader Tests Complete ===\n");
    return 0;
}
