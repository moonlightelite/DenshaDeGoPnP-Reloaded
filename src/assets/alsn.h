// alsn.h — ALSN sound container loader (clean-room reimplementation).
// Spec: BLOCK_K_SOUND.md, spec/structs/dgf_file_format_structs.h (DGF_ALSN_Header).
// ALSN is a PCM-with-loop container. .asn files often contain Ogg Vorbis payloads.
// Loader: ALSoundImp::CreateTry.
// This is NEW code written against the spec, not decompiled C.

#pragma once
#include "../gamelogic/core_types.h"
#include "allz.h"  // kAllzMagic, allzDecompress — used by loadAlsnCompressed
#include <cstdint>
#include <cstring>
#include <vector>
#include <stdexcept>
#ifdef DGF_HAS_VORBIS
#include <vorbis/vorbisfile.h>
#endif
namespace dgf {

// ── ALSN header (DGF_ALSN_Header, 32 bytes) ──
struct AlsnHeader {
    uint32_t magic;           // +0x00
    uint8_t  version;         // +0x04
    uint8_t  flags;           // +0x05
    uint8_t  channelCount;    // +0x06
    uint8_t  bitsPerSample;   // +0x07
    uint32_t sampleRate;      // +0x08
    uint32_t decodedPcmByteCount; // +0x0c
    uint32_t loopStartByte;   // +0x10
    uint32_t loopEndByte;     // +0x14
    uint32_t rawDataOffset;   // +0x18
    uint32_t reserved;        // +0x1c
};

// ── Parsed ALSN sound ──
struct AlsnSound {
    AlsnHeader header;
    std::vector<uint8_t> pcmData;     // decoded PCM data (or raw Ogg Vorbis payload)
    bool isOggVorbis;                 // true if the payload is Ogg Vorbis (not raw PCM)

    // Convenience accessors
    uint32_t channels() const { return header.channelCount; }
    uint32_t sampleRate() const { return header.sampleRate; }
    uint32_t bitsPerSample() const { return header.bitsPerSample; }
    uint32_t loopStart() const { return header.loopStartByte; }
    uint32_t loopEnd() const { return header.loopEndByte; }
    uint32_t dataBytes() const { return header.decodedPcmByteCount; }
};

// ── Load an ALSN sound from raw data ──
inline AlsnSound loadAlsn(const uint8_t* data, size_t dataSize) {
    if (dataSize < 32) {
        throw std::runtime_error("ALSN: too small for header");
    }

    AlsnSound sound;
    std::memcpy(&sound.header, data, 32);

    // Check for Ogg Vorbis payload (common in .asn files)
    // Ogg Vorbis pages start with "OggS" magic (0x5367674F)
    static constexpr uint32_t kOggMagic = 0x5367674F;  // "OggS" little-endian
    sound.isOggVorbis = false;
    // rawDataOffset == 0 means "unset" (real .asn files use this to mean the
    // payload immediately follows the fixed 32-byte header, not literal offset 0,
    // which would overlap the header itself).
    uint32_t dataOffset = sound.header.rawDataOffset;
    if (dataOffset == 0 || dataOffset >= dataSize) {
        dataOffset = 32;
    }

    if (dataOffset + 4 <= dataSize) {
        uint32_t payloadMagic;
        std::memcpy(&payloadMagic, data + dataOffset, 4);
        if (payloadMagic == kOggMagic) {
            sound.isOggVorbis = true;
        }
    }

    // Payload size: for Ogg Vorbis payloads the container's decoded byte
    // count is the *decompressed* size — the payload itself is the whole
    // file remainder past the header. Raw-PCM payloads use the declared
    // decoded byte count.
    uint32_t dataBytes;
    if (sound.isOggVorbis) {
        dataBytes = static_cast<uint32_t>(dataSize - dataOffset);
    } else {
        dataBytes = sound.header.decodedPcmByteCount;
        if (dataOffset + dataBytes > dataSize) {
            dataBytes = static_cast<uint32_t>(dataSize - dataOffset);
        }
    }

    sound.pcmData.resize(dataBytes);
    std::memcpy(sound.pcmData.data(), data + dataOffset, dataBytes);

    return sound;
}
// ── Load an ALSN sound from an ALLZ-compressed container ──
inline AlsnSound loadAlsnCompressed(const uint8_t* data, size_t dataSize) {
    // Check if ALLZ-compressed
    if (dataSize >= 4) {
        uint32_t magic;
        std::memcpy(&magic, data, 4);
        if (magic == kAllzMagic) {
            auto decompressed = allzDecompress(data, dataSize);
            return loadAlsn(decompressed.data(), decompressed.size());
        }
    }
    return loadAlsn(data, dataSize);
}

// ── Ogg Vorbis PCM decode (item 1: resolved) ──
// Real .asn game assets are Ogg-Vorbis-wrapped. This function decodes the
// Ogg Vorbis payload to PCM using libvorbisfile (libvorbis-dev, now installed).
// When DGF_HAS_VORBIS is defined, decodeOggVorbis() uses ov_clear() to decode
// the entire stream into interleaved PCM. When not defined, the raw payload
// is returned undecoded (caller must handle Ogg Vorbis separately).
#ifdef DGF_HAS_VORBIS
// Memory-read datasource for ov_open_callbacks (ov_callbacks needs vorbisfile.h, included above)

struct OggMemorySource {
    const uint8_t* data;
    size_t size;
    size_t pos;
};

static size_t oggReadFunc(void* ptr, size_t size, size_t nmemb, void* datasource) {
    OggMemorySource* src = static_cast<OggMemorySource*>(datasource);
    size_t avail = src->size - src->pos;
    size_t requested = size * nmemb;
    if (requested > avail) requested = avail;
    if (requested == 0) return 0;
    std::memcpy(ptr, src->data + src->pos, requested);
    src->pos += requested;
    return requested / size;
}
static int oggSeekFunc(void* datasource, ogg_int64_t offset, int whence) {
    OggMemorySource* src = static_cast<OggMemorySource*>(datasource);
    switch (whence) {
        case SEEK_SET: src->pos = static_cast<size_t>(offset); break;
        case SEEK_CUR: src->pos += static_cast<size_t>(offset); break;
        case SEEK_END: src->pos = src->size + static_cast<size_t>(offset); break;
    }
    if (src->pos > src->size) src->pos = src->size;
    return 0;
}
static int oggCloseFunc(void* datasource) { return 0; }
static long oggTellFunc(void* datasource) {
    OggMemorySource* src = static_cast<OggMemorySource*>(datasource);
    return static_cast<long>(src->pos);
}
#endif

// Decode an Ogg Vorbis payload to interleaved PCM.
// Returns the decoded PCM data, or empty vector on failure.
// When libvorbis is not available, returns the raw payload (caller handles).
inline std::vector<uint8_t> decodeOggVorbis(const uint8_t* data, size_t dataSize,
                                            int* outChannels = nullptr,
                                            uint32_t* outSampleRate = nullptr) {
    if (!data || dataSize == 0) return {};

#ifdef DGF_HAS_VORBIS
    OggMemorySource src{data, dataSize, 0};
    ov_callbacks cb = {oggReadFunc, oggSeekFunc, oggCloseFunc, oggTellFunc};
    OggVorbis_File vf;
    int error = ov_open_callbacks(&src, &vf, nullptr, 0, cb);
    if (error) return {};

    {
        vorbis_info* vi = ov_info(&vf, -1);
        if (vi) {
            if (outChannels) *outChannels = vi->channels;
            if (outSampleRate) *outSampleRate = static_cast<uint32_t>(vi->rate);
        }
    }

    std::vector<uint8_t> pcm;
    char buf[4096];
    long total = ov_pcm_total(&vf, -1);
    if (total > 0) {
        pcm.reserve(static_cast<size_t>(total) * 4);  // estimate 16-bit stereo
    }
    int bitstream = 0;
    while (true) {
        long bytes = ov_read(&vf, buf, sizeof(buf), 0, 2, 1, &bitstream);
        if (bytes == 0) break;
        if (bytes < 0) { ov_clear(&vf); return {}; }
        pcm.insert(pcm.end(), buf, buf + bytes);
    }
    ov_clear(&vf);
    return pcm;
#else
    // Without libvorbis, return the raw Ogg payload (caller handles or skips)
    if (outChannels) *outChannels = 0;
    if (outSampleRate) *outSampleRate = 0;
    return std::vector<uint8_t>(data, data + dataSize);
#endif
}

}  // namespace dgf
