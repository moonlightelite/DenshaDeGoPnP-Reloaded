"""Facade of module A: everything the textures (B) and models (C) modules need from one import.

    import sys; sys.path.insert(0, '<repo>/tools/pc_assets')
    from aar import lib
    lib.parse_aar(...), lib.build_aar(...), lib.AarEntry, lib.Aar                      (libaar: container)
    lib.parse_alms(...), lib.build_alms(...), lib.AlmsModel, lib.AlmsBlock, ...          (libalms: models, ALOD)
    lib.encode_etc1(...), lib.decode_etc1(...), lib.encode_ec1a(...), lib.build_atx(...)   (libetc)
    lib.pack(...)                                                                        (libpack)
"""

from .libaar import *      # noqa: F401,F403
from .libalms import *     # noqa: F401,F403
from .libetc import *      # noqa: F401,F403
from .libpack import *     # noqa: F401,F403
