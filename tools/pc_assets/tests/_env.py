"""Locations of the owner's data for the tests (every test skips when absent).

  PC_ASSETS_CD1 / PC_ASSETS_CD2   the two ISO images of the PC release
  PC_ASSETS_TREE                  an already extracted application tree (cddata/...)
  PC_ASSETS_ARM_DATA              the owner's ARM Data directory (golden reference)
"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
if TOOLS not in sys.path:
    sys.path.insert(0, TOOLS)


def _first_existing(*cands):
    for c in cands:
        if c and os.path.exists(c):
            return c
    return None


ROOT = os.path.abspath(os.path.join(TOOLS, '..', '..'))
CD1 = _first_existing(os.environ.get('PC_ASSETS_CD1'),
                      os.path.join(ROOT, 'DENGO_FINAL_JAP_PC_CD1.iso'))
CD2 = _first_existing(os.environ.get('PC_ASSETS_CD2'),
                      os.path.join(ROOT, 'DENGO_FINAL_JAP_PC_CD2.iso'))
TREE = _first_existing(os.environ.get('PC_ASSETS_TREE'))
ARM_DATA = _first_existing(os.environ.get('PC_ASSETS_ARM_DATA'))

need_isos = unittest.skipUnless(CD1 and CD2, 'PC ISO images not available')
need_tree = unittest.skipUnless(TREE and os.path.isdir(os.path.join(TREE or '', 'cddata')),
                                'extracted PC tree not available')
need_arm = unittest.skipUnless(ARM_DATA and os.path.isdir(ARM_DATA), 'ARM Data tree not available')
