"""Rebuild of the ARM build's *.aar / *.atx files from the PC release data.

  libaar    AAR (ALAR v2) container reader/writer
  libalms   ALMS v10 block + ALOD object-definition reader/writer
  libetc    ETC1 / EC1A texture codecs (+ optional C accelerator)
  libpack   texture-atlas packer
  lib       facade re-exporting the above

Standard library only (a C compiler is optional, for speed).
"""
