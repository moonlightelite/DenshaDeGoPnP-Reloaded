"""Shared types of the PC -> ARM Data converters.

A converter module exposes

    CLASSES = {'<class name>': 'one line description', ...}
    def build_jobs(ctx) -> list[Job]

`ctx` is a `Context`.  A `Job` produces exactly one output file of the ARM
Data tree (relative path `out_rel`, '/'-separated) from one or more files of
the extracted PC tree.  Jobs must be deterministic: the same inputs give the
same output bytes.  `produce(ctx)` returns the output bytes (or raises).
"""

import os


class Context:
    """What a converter gets to see.

    pc_root   directory of the extracted PC application tree (cddata/...)
    pc_index  {lower-case '/'-path: real '/'-path} of every PC file
    arm_ref   optional directory of the owner's ARM Data tree; used ONLY as
              golden reference for verification (never read when producing)
    """

    def __init__(self, pc_root, pc_index, arm_ref=None, log=print, arm_manifest=None,
                 compress='allz'):
        self.pc_root = pc_root
        self.pc_index = pc_index
        self.arm_ref = arm_ref
        self.log = log
        # {ARM relative path: armtree.ArmEntry}: the fingerprints of the expected ARM Data tree
        self.arm_manifest = arm_manifest if arm_manifest is not None else {}
        # 'allz': store files ALLZ-compressed wherever the ARM tree does; 'none': raw bytes
        self.compress = compress

    # -- PC side --------------------------------------------------------
    def pc_path(self, rel):
        """Real path of a PC file given a case-insensitive relative path."""
        real = self.pc_index.get(rel.lower())
        if real is None:
            raise KeyError('PC file not found: ' + rel)
        return os.path.join(self.pc_root, real)

    def pc_has(self, rel):
        return rel.lower() in self.pc_index

    def pc_read(self, rel):
        with open(self.pc_path(rel), 'rb') as f:
            return f.read()

    def pc_list(self, prefix=''):
        """Real relative paths below `prefix` (case-insensitive prefix match)."""
        p = prefix.lower()
        if p and not p.endswith('/'):
            p += '/'
        return sorted(r for k, r in self.pc_index.items() if k.startswith(p))

    # -- ARM golden side ---------------------------------------------------
    def arm_path(self, rel):
        if not self.arm_ref:
            return None
        p = os.path.join(self.arm_ref, rel)
        return p if os.path.exists(p) else None

    def arm_read(self, rel):
        p = self.arm_path(rel)
        if p is None:
            return None
        with open(p, 'rb') as f:
            return f.read()


class Job:
    """One output file."""

    def __init__(self, out_rel, klass, sources, produce, exact=True, note=''):
        self.out_rel = out_rel        # ARM Data relative path
        self.klass = klass            # coverage class name
        self.sources = sources        # PC relative paths that go into it
        self.produce = produce        # callable(ctx) -> bytes
        self.exact = exact            # True: expected byte-identical to the ARM file
        self.note = note
