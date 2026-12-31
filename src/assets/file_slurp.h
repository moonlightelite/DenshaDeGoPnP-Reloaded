// file_slurp.h - whole-file read of an open stream.
//
// NEW code (no original counterpart): the game data is read through the host file system, where the original reads through
// its CD queue (CdBuffLoadFile). std::vector(istreambuf_iterator, istreambuf_iterator) copies byte by byte through the stream
// buffer, ~5 ns/byte on the MinGW runtime (a 10.6 MB texture archive: 55 ms against 7 ms for one read(); a run start reads
// ~60 MB of archives). slurp() sizes the vector from the stream length and reads it in one call; the bytes are the same.
#pragma once

#include <cstddef>
#include <cstdint>
#include <istream>
#include <iterator>
#include <vector>

namespace dgf {

// Reads from the stream's current position to its end. An unopened or failed stream yields an empty vector (as the iterator
// form did); a stream that cannot seek falls back to the byte iterator.
inline std::vector<uint8_t> slurp(std::istream& is) {
    std::vector<uint8_t> v;
    if (!is.good()) return v;
    const std::istream::pos_type here = is.tellg();
    if (here != std::istream::pos_type(-1)) {
        is.seekg(0, std::ios::end);
        const std::istream::pos_type end = is.tellg();
        if (end != std::istream::pos_type(-1) && end >= here) {
            is.seekg(here);
            v.resize(static_cast<size_t>(end - here));
            if (!v.empty()) is.read(reinterpret_cast<char*>(v.data()), static_cast<std::streamsize>(v.size()));
            v.resize(static_cast<size_t>(is.gcount()));
            return v;
        }
        is.clear();
        is.seekg(here);
    }
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(is)), std::istreambuf_iterator<char>());
}

}  // namespace dgf
