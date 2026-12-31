#!/usr/bin/env python3
"""x64_layout_audit.py - find structs whose layout differs between the 32-bit ARM build and a 64-bit host.

The port mirrors the original's 32-bit ARM structs. A struct that holds a pointer (or a long / size_t) is bigger on a 64-bit
host, so code that reads or writes its fields at the ORIGINAL's raw byte offsets hits the wrong field (the guide icons bug,
88e408b5). This tool lists every such struct from two DWARF object files of the same translation unit:

    # 32-bit (on the RPi5, native armhf):
    g++ -march=armv7-a+fp+simd -mfloat-abi=hard -Isrc -O0 -g -fno-eliminate-unused-debug-types -std=gnu++17 -w -c src/main.cpp -o main32.o
    # 64-bit (any x86_64 Linux host; or the mingw-w64 cross compiler's ELF-less objects are NOT supported, use Linux x86_64):
    g++ -Isrc -O0 -g -fno-eliminate-unused-debug-types -std=gnu++17 -w -c src/main.cpp -o main64.o

    python3 -I tools/x64_layout_audit.py main32.o main64.o [--all] [--json out.json]

For every struct/class/union with a different size or any member at a different offset it prints one block:
the declaration (file:line), both sizes, and each member with both offsets, flagged '*' when it moved and 'P' when
the member is (or contains) a pointer-width type. 'first moved' is the first member that shifts: every raw-offset access at or after
it in ARM numbering hits the wrong field on a 64-bit host.
"""
import json
import sys

from elftools.common.exceptions import ELFRelocationError
from elftools.elf.elffile import ELFFile
from elftools.elf import relocation as _reloc

# pyelftools stops at the first relocation it does not know (the ARM objects carry exception-table relocs in the
# debug sections); the type DIEs only need the ones it does know (string / section offsets), so skip the others.
_orig_apply = _reloc.RelocationHandler._do_apply_relocation


def _tolerant_apply(self, stream, reloc, symtab):
    try:
        return _orig_apply(self, stream, reloc, symtab)
    except ELFRelocationError:
        return None


_reloc.RelocationHandler._do_apply_relocation = _tolerant_apply

SKIP_NS = ('std', '__gnu_cxx', '__gnu_debug', '__cxxabiv1', '__cxx11', '__detail')
PTR_NAMES = ('long', 'size_t', 'ptrdiff_t', 'intptr_t', 'uintptr_t', 'ssize_t')


class Dw:
    def __init__(self, path):
        self.f = open(path, 'rb')
        self.elf = ELFFile(self.f)
        self.dwarf = self.elf.get_dwarf_info()
        self.addr = self.elf.elfclass // 8

    def attr(self, die, name):
        a = die.attributes.get(name)
        return a.value if a is not None else None

    def strattr(self, die, name):
        v = self.attr(die, name)
        return v.decode('utf-8', 'replace') if isinstance(v, bytes) else v

    def target(self, die):
        a = die.attributes.get('DW_AT_type')
        if a is None:
            return None
        return die.get_DIE_from_attribute('DW_AT_type')

    def qualname(self, die):
        parts = []
        p = die
        while p is not None:
            if p.tag in ('DW_TAG_namespace', 'DW_TAG_structure_type', 'DW_TAG_class_type', 'DW_TAG_union_type'):
                n = self.strattr(p, 'DW_AT_name')
                parts.append(n if n else '<anon@%x>' % p.offset)
            p = p.get_parent()
        return '::'.join(reversed(parts))

    def typestr(self, die, depth=0):
        """(text, size, has_ptr)"""
        if die is None:
            return ('void', 0, False)
        if depth > 12:
            return ('...', 0, False)
        t = die.tag
        if t == 'DW_TAG_base_type':
            n = self.strattr(die, 'DW_AT_name')
            return (n, self.attr(die, 'DW_AT_byte_size') or 0, n in PTR_NAMES or n in ('long int', 'long unsigned int'))
        if t in ('DW_TAG_pointer_type', 'DW_TAG_reference_type', 'DW_TAG_rvalue_reference_type', 'DW_TAG_ptr_to_member_type'):
            s, _, _ = self.typestr(self.target(die), depth + 1)
            return (s + '*', self.attr(die, 'DW_AT_byte_size') or self.addr, True)
        if t in ('DW_TAG_const_type', 'DW_TAG_volatile_type', 'DW_TAG_restrict_type', 'DW_TAG_atomic_type'):
            return self.typestr(self.target(die), depth + 1)
        if t in ('DW_TAG_typedef', 'DW_TAG_unspecified_type'):
            n = self.strattr(die, 'DW_AT_name')
            s, sz, hp = self.typestr(self.target(die), depth + 1)
            return (n or s, sz, hp or (n in PTR_NAMES))
        if t == 'DW_TAG_array_type':
            s, sz, hp = self.typestr(self.target(die), depth + 1)
            cnt = 1
            dims = ''
            for c in die.iter_children():
                if c.tag == 'DW_TAG_subrange_type':
                    ub = self.attr(c, 'DW_AT_upper_bound')
                    c2 = self.attr(c, 'DW_AT_count')
                    n = (c2 if c2 is not None else (ub + 1 if isinstance(ub, int) else 0))
                    cnt *= n
                    dims += '[%d]' % n
            return (s + dims, sz * cnt, hp)
        if t in ('DW_TAG_structure_type', 'DW_TAG_class_type', 'DW_TAG_union_type'):
            return (self.qualname(die), self.attr(die, 'DW_AT_byte_size') or 0, False)
        if t == 'DW_TAG_enumeration_type':
            return (self.strattr(die, 'DW_AT_name') or 'enum', self.attr(die, 'DW_AT_byte_size') or 4, False)
        if t == 'DW_TAG_subroutine_type':
            return ('fn', self.addr, True)
        return (t, 0, False)

    def structs(self):
        out = {}
        for cu in self.dwarf.iter_CUs():
            files = None
            try:
                lp = self.dwarf.line_program_for_CU(cu)
                files = lp['file_entry'] if lp else None
                dirs = lp['include_directory'] if lp else None
                ver = lp['version'] if lp else 4
            except Exception:
                files = None
            # Walk namespaces and struct bodies only (function bodies hold no layout we need and are most of the DWARF);
            # the standard library is skipped: its types are not mirrors of the original's structs.
            stack = [cu.get_top_DIE()]
            while stack:
                d = stack.pop()
                for c in d.iter_children():
                    if c.tag == 'DW_TAG_namespace':
                        if self.strattr(c, 'DW_AT_name') in SKIP_NS:
                            continue
                        stack.append(c)
                    elif c.tag in ('DW_TAG_structure_type', 'DW_TAG_class_type', 'DW_TAG_union_type'):
                        stack.append(c)
                        self.take(c, out, files, ver if files else 4)
        return out

    def take(self, die, out, files, ver):
        if self.attr(die, 'DW_AT_declaration'):
            return
        size = self.attr(die, 'DW_AT_byte_size')
        if size is None:
            return
        name = self.qualname(die)
        if name.startswith('std::') or name.startswith('__gnu_cxx') or '<anon@' in name.split('::')[0] and False:
            return
        members = []
        for c in die.iter_children():
            if c.tag != 'DW_TAG_member':
                continue
            if self.attr(c, 'DW_AT_external') or self.attr(c, 'DW_AT_declaration'):
                continue  # static member
            off = self.attr(c, 'DW_AT_data_member_location')
            if off is None:
                off = 0
            if not isinstance(off, int):
                continue
            ts, sz, hp = self.typestr(self.target(c))
            bsz = self.attr(c, 'DW_AT_bit_size')
            members.append({'n': self.strattr(c, 'DW_AT_name') or '?', 'off': off, 'size': sz, 'type': ts, 'ptr': hp, 'bits': bsz})
        # base classes
        bases = []
        for c in die.iter_children():
            if c.tag == 'DW_TAG_inheritance':
                off = self.attr(c, 'DW_AT_data_member_location') or 0
                ts, sz, hp = self.typestr(self.target(c))
                bases.append({'n': '<base ' + ts + '>', 'off': off if isinstance(off, int) else 0, 'size': sz, 'type': ts, 'ptr': False, 'bits': None})
        decl = ''
        fi = self.attr(die, 'DW_AT_decl_file')
        ln = self.attr(die, 'DW_AT_decl_line')
        if files is not None and fi is not None:
            try:
                idx = fi if ver >= 5 else fi - 1
                fe = files[idx]
                decl = fe.name.decode('utf-8', 'replace') + ':' + str(ln)
            except Exception:
                decl = '?:%s' % ln
        key = name
        # anonymous or duplicate names: disambiguate by decl
        if key in out and out[key]['decl'] != decl:
            key = key + '@' + decl
        out[key] = {'size': size, 'decl': decl, 'members': bases + members}


def main():
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    show_all = '--all' in sys.argv
    jpath = None
    if '--json' in sys.argv:
        jpath = sys.argv[sys.argv.index('--json') + 1]
        args = [a for a in args if a != jpath]
    if len(args) != 2:
        print(__doc__)
        return 2
    s32 = Dw(args[0]).structs()
    s64 = Dw(args[1]).structs()
    rows = []
    for k in sorted(set(s32) & set(s64)):
        a, b = s32[k], s64[k]
        am = {m['n']: m for m in a['members']}
        bm = {m['n']: m for m in b['members']}
        moved = []
        for m in a['members']:
            o = bm.get(m['n'])
            if o is None:
                continue
            if o['off'] != m['off'] or o['size'] != m['size']:
                moved.append((m, o))
        if a['size'] != b['size'] or moved:
            rows.append((k, a, b, moved))
        elif show_all:
            rows.append((k, a, b, moved))
    only = sorted(set(s32) ^ set(s64))
    print('# structs: %d in 32-bit, %d in 64-bit, %d common, %d differ, %d in only one' % (
        len(s32), len(s64), len(set(s32) & set(s64)), sum(1 for r in rows if r[1]['size'] != r[2]['size'] or r[3]), len(only)))
    res = []
    for k, a, b, moved in rows:
        print('\n%s  [%s]  size32=0x%x size64=0x%x%s' % (k, a['decl'], a['size'], b['size'], '' if a['size'] != b['size'] else '  (same size)'))
        first = None
        bm = {m['n']: m for m in b['members']}
        for m in a['members']:
            o = bm.get(m['n'])
            o64 = o['off'] if o else -1
            flag = '*' if (o and (o['off'] != m['off'] or o['size'] != m['size'])) else ' '
            if flag == '*' and first is None:
                first = m['n']
            print('  %s +0x%03x -> +0x%03x  %-24s %-28s size %d->%d%s' % (flag, m['off'], o64, m['n'], m['type'][:28], m['size'], o['size'] if o else -1, ' P' if m['ptr'] else ''))
        print('  first moved: %s' % first)
        res.append({'name': k, 'decl': a['decl'], 'size32': a['size'], 'size64': b['size'], 'first_moved': first,
                    'members': [{'n': m['n'], 'off32': m['off'], 'off64': (bm[m['n']]['off'] if m['n'] in bm else None),
                                 'size32': m['size'], 'size64': (bm[m['n']]['size'] if m['n'] in bm else None), 'type': m['type']} for m in a['members']]})
    if jpath:
        json.dump(res, open(jpath, 'w'), indent=1)
    return 0


if __name__ == '__main__':
    sys.exit(main())
