import re

import os
HDR = os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../src/assets/oki_line_tokens.h')
_txt = None


def _load():
    global _txt
    if _txt is None:
        _txt = open(HDR).read()
    return _txt


def _array(name):
    txt = _load()
    m = re.search(name + r'\[[^\]]*\]\s*=\s*\{(.*?)\};', txt, re.S)
    body = m.group(1)
    vals = [int(v, 0) for v in re.findall(r'0x[0-9a-fA-F]+|\d+', body)]
    return vals


def yamb_tokens():
    sizes = _array('kOkiYamanoteBAreaSizes')
    toks = _array('kOkiYamanoteBTokens')
    return sizes, toks


def yama_tokens():
    sizes = _array('kOkiYamanoteAAreaSizes')
    toks = _array('kOkiYamanoteATokens')
    return sizes, toks


def entry_id(sizes, toks, area, model):
    off = sum(sizes[:area])
    if model < 0 or model >= sizes[area]:
        return None
    t = toks[off + model]
    if t == 0:
        return None
    return 0x44000000 | (t & 0xffffff)


if __name__ == '__main__':
    s, t = yamb_tokens()
    print('B sizes', s, 'total', sum(s), len(t))
    s, t = yama_tokens()
    print('A sizes', s, 'total', sum(s), len(t))
