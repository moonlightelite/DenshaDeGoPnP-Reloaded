// evs_extra_words.h - the words of the EVENT-SYSTEM study (2026-11-12, local/research/event_system_2026-11-12.md), appended to nat_words.h by
//   EXTRA_WORDS=tools/lane/evs_extra_words.h tools/lane/nat_deploy.sh evs_lane      (own lane directory ~/evs_lane, tools/lane/orig_nat_census.sh with NAT_LANE=$HOME/evs_lane)
// Addresses: Ghidra + Binary Ninja of the original ELF (image base 0x8000).
//   the lever / condition mechanism of a stop-line overrun (item 5): GameConditionBk 0x6d74d0 (GameCondition 0x6d74cc is the `gc` word), setNochBrake's nochMax block
//   (0x6e17ac: nochMax +0, brakeMax +4, Dnoch +0xc = 0x6e17b8, Dbrake +0x10 = 0x6e17bc, DbrakeMax +0x14, hardBrakeFlg +0x18 = 0x6e17c4) - the forced path writes Dnoch = 0 / Dbrake = brakeMax,
//   the unforced one Dnoch = min(Notch, 5) / Dbrake = Brake;
//   _NowSection 0x6ec174 and the event cursors: _EventGamePoint 0x6d310c (the head), Sound 0x6d3110, Effect 0x6d3114, Taikou 0x6d3118, _EventGamePoint1000 0x6d3120, _EventGamePointBack 0x6d3134,
//   _EventGameList 0x6d30d0 (the list base: index = (pointer - base) / 0x24);
//   the map-animation counter (item 6): _MapRendFlag 0x6e6d1c (RendMap returns at once when it is 0), the tags of _MapOkiAnimTable_Tokaido 0x50f1d8 (16 bytes per tag: model +0, sequence table +4,
//   sequence_index +8, frame_index +0xc; two tags, 0x2557 / 0x2558) and of _MapOkiAnimTable_Chuo 0x556f4c (first two tags); MapAnimModAll 0x1ef094 advances frame_index once per RendMap call.
    {"gcbk", 0x6d74d0, 'x'}, {"dnoch", 0x6e17b8, 'i'}, {"dbrake", 0x6e17bc, 'i'}, {"hardbrk", 0x6e17c4, 'i'},
    {"nowsec", 0x6ec174, 'i'}, {"egl", 0x6d30d0, 'x'}, {"egp", 0x6d310c, 'x'}, {"esp", 0x6d3110, 'x'}, {"eep", 0x6d3114, 'x'}, {"etp", 0x6d3118, 'x'}, {"egp1k", 0x6d3120, 'x'}, {"egpb", 0x6d3134, 'x'},
    {"rflag", 0x6e6d1c, 'i'},
    {"mat0s", 0x50f1e0, 'i'}, {"mat0f", 0x50f1e4, 'i'}, {"mat1s", 0x50f1f0, 'i'}, {"mat1f", 0x50f1f4, 'i'},
    {"mac0s", 0x556f54, 'i'}, {"mac0f", 0x556f58, 'i'}, {"mac1s", 0x556f64, 'i'}, {"mac1f", 0x556f68, 'i'},
//   the LIVE lists (hold of 2026-11-12: the static ELF tables above never advanced in a Tokaido 44 run; the stage row's list is another one): ty 'm', code = (time mode row << 8) | (tag << 4) | field
//   (0 model id, 1 sequence_index, 2 frame_index), rows 0..3, tags 0 and 1 (stop_gate.c rd_maplist)
    {"ml0m", 0x000, 'm'}, {"ml0s", 0x001, 'm'}, {"ml0f", 0x002, 'm'}, {"ml1m", 0x010, 'm'}, {"ml1s", 0x011, 'm'}, {"ml1f", 0x012, 'm'},
    {"ml2m", 0x100, 'm'}, {"ml2s", 0x101, 'm'}, {"ml2f", 0x102, 'm'}, {"ml3m", 0x110, 'm'}, {"ml3s", 0x111, 'm'}, {"ml3f", 0x112, 'm'},
    {"ml4m", 0x200, 'm'}, {"ml4s", 0x201, 'm'}, {"ml4f", 0x202, 'm'}, {"ml5m", 0x210, 'm'}, {"ml5s", 0x211, 'm'}, {"ml5f", 0x212, 'm'},
    {"ml6m", 0x300, 'm'}, {"ml6s", 0x301, 'm'}, {"ml6f", 0x302, 'm'}, {"ml7m", 0x310, 'm'}, {"ml7s", 0x311, 'm'}, {"ml7f", 0x312, 'm'},
//   the controller path (ReadControl 0x1b633c, motherTask: ttReadPad, ReadControl, setGameKey every tick BEFORE GameTask): _PnPNotch 0x6d2100 / _PnPBrake 0x6d20fc copied to Noch 0x6d1a40 / Brake 0x6d1a38,
//   the normal path writes _Noch_raw 0x6d2160 / _Brake_raw 0x6d2164 and derives Notch 0x6d1a44 / Brake 0x6d1a3c (clamped to 9); setNochBrake's unforced path (isdencon 2) only clamps them
    {"pnpn", 0x6d2100, 'i'}, {"pnpb", 0x6d20fc, 'i'}, {"nochr", 0x6d2160, 'i'}, {"brker", 0x6d2164, 'i'}, {"noch40", 0x6d1a40, 'i'}, {"brk38", 0x6d1a38, 'i'},
