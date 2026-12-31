// stop_rows.cpp - which station-result replay rig does the FIRST arrival of every route (chip) of every diagram use?
//
// The replay camera (setCameraLib case 4) reads the schedule row `station_status+8 + 1` (the stop's row) word +0x1c: low byte = the rig, 0x100 = the
// mirror flag. A route (the route-select page's chip, diagram_leg.h) starts at row rs and the first arrival is the first stop row after it; this
// lists, per line / diagram / route, rs, re, the first stop row and its camera word (one line each), so that a station-result capture of the
// original (tools/lane/orig_stop_capture.sh, DIAGRAM_LINE / DIAGRAM_ROW / DIAGRAM_CHIP) can be chosen to see a given rig on its first leg.
//   dgf_stop_rows            all lines; columns: line diagram route rs re firstStopRow camWord rig mirror title
#include <cstdio>
#include <cstdlib>

#include "gamelogic/diagram_leg.h"
#include "gamelogic/menu_flow.h"

using namespace dgf;

int main() {
    for (int line = 0; line <= 3; ++line) {
        const int count = diagramCountForLine(line);
        for (int d = 0; d < count; ++d) {
            const DiagramSchedule* dia = diagramForCursor(line, d);
            if (dia == nullptr) continue;
            for (int route = 0; route < 5; ++route) {
                DiagramSchedule leg;
                int seqOff = 0, stopOff = 0;
                if (!diagramLeg(*dia, route, &leg, &seqOff, &stopOff)) continue;
                const int rs = seqOff, re = seqOff + static_cast<int>(leg.stationSeqKeys.size()) - 1;
                int first = -1;
                for (int i = rs + 1; i <= re; ++i) {
                    const int mode = static_cast<size_t>(i) < dia->stationSeqModes.size() ? dia->stationSeqModes[static_cast<size_t>(i)] : 1;
                    if (mode != 0) { first = i; break; }
                }
                const int w = (first >= 0 && static_cast<size_t>(first) < dia->stationSeqCamWords.size()) ? dia->stationSeqCamWords[static_cast<size_t>(first)] : -1;
                std::printf("%d %d %d %d %d %d %d rig=%d mirror=%d %s\n", line, d, route, rs, re, first, w, w & 0xff, (w & ~0xff) == 0x100 ? 1 : 0,
                            dia->title);
            }
        }
    }
    return 0;
}
