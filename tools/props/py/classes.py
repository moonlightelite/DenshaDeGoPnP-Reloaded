"""Prop class table for the YamanoteB area-1 oki models (names from the offline model renders, props area, 2026-10-17)."""
CLASSES = {
    'tree': [562, 563, 564, 567, 568, 569, 571, 572, 573, 574],
    'bush_hedge': [565, 566, 130, 131, 576, 570],
    'fence': [336, 337, 338, 339, 580, 591, 593, 594, 595, 596, 457, 335, 334],
    'sign_hanging': [114, 115, 116, 117, 118, 119, 120, 121, 549, 550, 551, 552, 553, 554, 555, 556, 558],
    'sign_line': [154, 155, 156, 496, 497, 498, 543],
    'billboard': [585, 586, 587, 588, 589, 590],
    'pole_post': [162, 544, 129],
    'vehicle': [31, 32, 33, 34, 35, 38, 39],
    'equipment': [495, 545, 546, 547, 548, 557],
    'shed_house': [45, 46, 47, 48, 49, 50, 51, 52, 63, 64, 65, 134, 135],
    'catenary_support': [163, 164, 165, 166, 167, 581, 582, 583],
    'station_structure': list(range(506, 533)) + [536],
    'ground_plate': [110, 111, 127, 128, 289, 274, 275, 289, 577, 578, 579, 513, 514, 515, 96, 98, 99, 100, 101, 102, 106, 107, 113, 20, 537],
}
MODEL_CLASS = {}
for _c, _ms in CLASSES.items():
    for _m in _ms:
        MODEL_CLASS.setdefault(_m, _c)
NAMES = list(CLASSES.keys()) + ['other']
def class_of(m):
    return MODEL_CLASS.get(m, 'other')
