#!/usr/bin/env python3
"""replay_init_table.py [--emit] - the replayData image written by _GLOBAL__sub_I_setCameraLib (0x1856f0, Ghidra decompile, offset:value pairs in the order of the decompile)
as 36 rigs x 9 words, compared with the table of native_ports.h replayCamRigs() (--emit prints the rows for it). The pairs were read from Ghidra's decompile and checked against the
original's own station-result cameras (tools/lane/rig_cam_final.py: rigs 0, 1, 5, 6, 11, 12 match exactly) and, when run, a memory dump of the running
original (tools/lane/orig_mem_dump.sh)."""
import re
import struct
import sys

PAIRS = """
0:0 48:0x40933333 112:0x40c33333 4:0x409ccccd 120:0x408ccccd 8:0xc0066666 12:0x40666666 40:0x4019999a 56:0x3ff33333 60:0xbf4ccccd 64:0xbecccccd
80:0xbfcccccd 84:0x4059999a 44:0xc059999a 148:0x4039999a 20:0 24:0 28:0 92:0 96:0 116:0 76:0xc0333333 100:0xbf800000 128:0x3f99999a 132:0x3dcccccd
136:0x3f4ccccd 152:0xc019999a 36:1 72:1 108:1 144:1 156:0x40b33333 168:0x3dcccccd 332:0xc019999a 316:0x3fcccccd 192:0x40a00000 200:0x3f800000
204:0xbe4ccccd 308:0xbe4ccccd 164:0x3f19999a 224:0xbfb33333 228:0x40833333 172:0x3f4ccccd 240:0xbf333333 276:0xbf333333 264:0x4089999a
312:0xbf4ccccd 336:0x41000000 296:0xbfd9999a 184:0xc0333333 208:0 236:0 244:0 272:0 280:0 220:0x404ccccd 188:0xbff33333 260:0xbff33333
292:0xc0266666 180:1 216:1 252:1 288:1 324:1 256:0xc02ccccd 300:0x40900000 328:0xc00ccccd 444:0x40c9999a 400:0x4059999a 492:0xbfcccccd
496:0xbecccccd 476:0xc0200000 508:0x3ff33333 512:0xc0333333 368:0xbfe66666 452:0x3f99999a 388:0xc0accccd 436:0x40733333 408:0x40c00000
384:0xc039999a 472:0xc039999a 344:0x3f000000 348:0xbf800000 364:0xc0266666 380:0x40b33333 404:0xc0266666 424:0 456:0 480:0x40b33333
352:0x3fd9999a 372:0x40b9999a 416:0x3e99999a 420:0xbf99999a 440:0xbf99999a 360:1 396:1 432:1 468:1 504:1 460:0x3fa66666 516:0x40b33333
600:0xbf99999a 528:0xbfcccccd 636:0xbf99999a 532:0xbecccccd 544:0xbf333333 564:0xbfb33333 668:0x400ccccd 656:0xc0066666 672:0xbf4ccccd
580:0xbf666666 596:0x40000000 488:0x40066666 524:0x40066666 568:0 584:0x3e99999a 588:0x40b9999a 604:0 616:0xbf800000 632:0x3fa66666 640:0
652:0x40066666 660:0x40b9999a 676:0 688:0xbf800000 548:0x3f333333 620:0x3f333333 552:0x40a9999a 540:1 576:1 612:1 648:1 684:1 624:0x40a9999a
692:0x3f000000 696:0x40a00000 724:0xc039999a 708:0xbfd9999a 728:0xbf8ccccd 740:0x40133333 744:0xbfa66666 560:0xbdcccccd 704:0x40066666
712:0xbdcccccd 732:0x40900000 748:0 760:0xc0266666 764:0xc0266666 768:0x40900000 784:0 796:0xc0266666 800:0xc0266666 804:0x40900000 820:0
836:0xc0066666 840:0x40900000 856:0 776:0x3fb33333 812:0x3fb33333 780:0xc0000000 816:0xc0000000 852:0xc0000000 720:1 756:1 792:1 828:1 864:1
832:0xc0133333 888:0xc0000000 1012:0xc0266666 904:0x409ccccd 912:0x40666666 940:0xc039999a 920:0xc0400000 984:0x40e00000 944:0xbfe66666
960:0xbdcccccd 992:0x40200000 948:0x40666666 976:0x4019999a 996:0xbf19999a 1028:0xbe4ccccd 956:0x3fd9999a 1020:0x40b66666 1032:0xbf000000
872:0xc0066666 908:0xc0066666 980:0xc02ccccd 1008:1 1016:0xc02ccccd 848:0x3fc00000 868:0xc0133333 876:0x40900000 884:0x3fc00000 892:0
924:0xbf800000 928:0 964:0 900:1 936:1 972:1 1036:0x402ccccd 1064:0x3fc00000 1120:0x40b66666 1100:0x3fc00000 1128:0x40066666 1124:0x3e99999a
1144:0 1136:0 1140:0 1052:0xbf000000 1088:0xbf000000 1048:0xc02ccccd 1156:0xc039999a 1072:0xbe99999a 1104:0x3ecccccd 1108:0xbe99999a
1160:0xbfcccccd 1000:0x402ccccd 1172:0xc00ccccd 1084:0xc02ccccd 1192:0x402ccccd 1044:1 1080:1 1116:1 1152:1 1188:1 1176:0xbf800000 1180:0
1212:0xbf800000 1056:0x40accccd 1092:0x40accccd 1164:0x40accccd 1068:0x3ecccccd 1196:0xc0533333 1200:0x40800000 1216:0 1224:1 1208:0x3fe66666
1260:1 1236:0x40800000 1228:0xc02ccccd 1232:0xc02ccccd 1244:0x3f19999a 1272:0x40800000 1248:0xbf333333 1280:0x3f4ccccd 1252:0xbecccccd
1284:0xbf333333 1264:0xc039999a 1268:0xc00ccccd 1288:0xbecccccd
"""
img = [0] * 324
seen = {}
for tok in PAIRS.split():
    o, v = tok.split(':')
    o, v = int(o), int(v, 0)
    assert o % 4 == 0 and o // 4 < 324, tok
    if o in seen and seen[o] != v:
        print('CONFLICT at', o, hex(seen[o]), hex(v))
    seen[o] = v
    img[o // 4] = v
print('%d offsets written' % len(seen))
f = lambda v: struct.unpack('<f', struct.pack('<I', v))[0]
import os
NP = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'src', 'gamelogic', 'native_ports.h')
src = open(NP).read()
blk = re.search(r'static const RigWords kW\[36\] = \{(.*?)\n    \};', src, re.S).group(1)
port = []
for row in re.findall(r'\{\{([^}]*)\}\}', blk):
    port.append([int(x, 16) if x.strip().startswith('0x') else int(x) for x in row.split(',')])
bad = []
for r in range(36):
    w = img[r * 9:(r + 1) * 9]
    same = (w == port[r])
    if not same:
        bad.append(r)
    print('rig %2d %s  init: flag %d ax %6.2f ay %6.2f da %5.2f | bx %6.2f by %6.2f dc %5.2f  w4 %d w8 %d' % (r, 'same' if same else 'DIFF', w[0], f(w[1]), f(w[2]), f(w[3]), f(w[5]), f(w[6]), f(w[7]), w[4], w[8]))
print('differing rigs:', bad)
if len(sys.argv) > 1 and sys.argv[1] == '--emit':
    for r in range(36):
        w = img[r * 9:(r + 1) * 9]
        print('        {{%s}},' % ', '.join(('0x%x' % v) if v > 9 else str(v) for v in w))
