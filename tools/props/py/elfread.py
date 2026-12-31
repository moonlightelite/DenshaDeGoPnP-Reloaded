import struct, sys

ELF = '$HOME/code/dgtyp3zzzz.tar/dgf'
data = open(ELF, 'rb').read()
# ELF32 LE program headers
e_phoff = struct.unpack_from('<I', data, 0x1c)[0]
e_phentsize, e_phnum = struct.unpack_from('<HH', data, 0x2a)
segs = []
for i in range(e_phnum):
    p_type, p_offset, p_vaddr, p_paddr, p_filesz, p_memsz, p_flags, p_align = struct.unpack_from('<8I', data, e_phoff + i * e_phentsize)
    if p_type == 1:
        segs.append((p_vaddr, p_offset, p_filesz, p_memsz))


def va2off(va):
    for (v, o, fs, ms) in segs:
        if v <= va < v + fs:
            return o + (va - v)
    return None


def read(va, n):
    o = va2off(va)
    if o is None:
        return None
    return data[o:o + n]


def u32(va):
    b = read(va, 4)
    return struct.unpack('<I', b)[0] if b else None


def i16list(va, maxn=4096):
    out = []
    for i in range(maxn):
        b = read(va + 2 * i, 2)
        if b is None:
            break
        v = struct.unpack('<h', b)[0]
        if v < 0:
            break
        out.append(v)
    return out


if __name__ == '__main__':
    for name, va in [('delete(row0)', 0x52ebf8), ('human(row0)', 0x52eca8), ('flare_model(row1)', 0x52ebf0)]:
        print(name, hex(va), len(i16list(va)))
