import sys, os, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import elfread

HDR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../src/gamelogic/stage_data_tbl.h')
txt = open(HDR).read()
m = re.search(r'constexpr StageDataTable kStageDataTables\[14\] = \{(.*?)\n\};', txt, re.S)
rows = re.findall(r'\{(0x[0-9a-f]+), (-?\d+), (-?\d+), (-?\d+), ((?:0x[0-9a-f]+(?:, )?){19}), (-?\d+)\}', m.group(1))
names = ['area_pac_tbl', 'sec_txm_tbl', 'train_signal_tbl', 'flare_tree', 'flare_model_list', 'delete_model_list', 'wire_model_list',
         'map_anim_list', 'afar_model_list', 'move_model_list', 'tree_grp', 'stage_anim_func', 'sig_anim_tbl', 'human_model_list',
         'reflection_model_list', 'scroll_model_list', 'stage_id_list', 'archive_name_list', 'stage_rail_id_list']
print('rows', len(rows))
for i, r in enumerate(rows):
    vals = [int(v, 16) for v in r[4].split(', ')]
    d = dict(zip(names, vals))
    out = []
    for k in ('flare_model_list', 'delete_model_list', 'move_model_list', 'human_model_list', 'reflection_model_list'):
        va = d[k]
        if va:
            lst = elfread.i16list(va)
            out.append('%s=%d' % (k.replace('_model_list', ''), len(lst)))
        else:
            out.append('%s=-' % k.replace('_model_list', ''))
    print('row %d va=%s map=%s %s' % (i, r[0], r[1], ' '.join(out)))
