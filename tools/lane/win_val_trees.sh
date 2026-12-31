#!/bin/bash
# win_val_trees.sh base BASE_DATA_DIR | tree NAME TREE_DATA_DIR [BASE_DATA_DIR]
#
# Data trees for the progressive aar integration tests on the Windows PC (the second implementation lane; its frames are only
# comparable with each other, not with the RPi5 md5s).  Files live under WIN_ROOT\aarval\ (own directory).
#   base  NAME=T0: tar-streams BASE_DATA_DIR (the known-good tree) minus the *.mp4 movies to aarval\T0\Data
#   tree  NAME: a link tree aarval\NAME\Data = junction to T0's cddata + hard links of T0's top-level files, with the files in which
#         the local TREE_DATA_DIR differs from BASE_DATA_DIR (different inode: val_trees.py trees share the base's inodes) replaced
#         by the tree's own copies (streamed as a tar).  No asset bytes are kept anywhere but on the PC (outside git).
# Environment (required, see win_aarval.sh): WIN_HOST, WIN_SSH_KEY, WIN_H, WIN_ROOT (backslash form, e.g. C:\Users\NAME\densha).
set -eu
WIN=${WIN_HOST:?set WIN_HOST}
KEY=${WIN_SSH_KEY:?set WIN_SSH_KEY}
H=${WIN_H:?set WIN_H}
WR=${WIN_ROOT:?set WIN_ROOT}
O=(-i "$KEY" -o IdentitiesOnly=yes -o BatchMode=yes)
W="${WR//\\//}/aarval"          # forward-slash form for tar -C
B="$WR\\aarval"                 # backslash form for cmd
case "${1:-}" in
  base)
    SRC=$2
    $H cmd "rmdir /s /q $B\\T0 & mkdir $B\\T0\\Data" > /dev/null 2>&1 || true
    tar cf - -C "$SRC" --exclude='*.mp4' --exclude='.pc_assets_*' . | ssh "${O[@]}" "$WIN" "tar -xf - -C $W/T0/Data"
    $H cmd "dir $B\\T0\\Data /b | find /c /v \"\""
    ;;
  tree)
    NAME=$2; TREE=$3; BASE=${4:-}
    case "$NAME" in *[!A-Za-z0-9_]*|"") echo "bad name" >&2; exit 2;; esac
    TMP=$(mktemp -d)
    python3 -I - "$TREE" "${BASE:-/dev/null}" "$TMP" <<'PY'
import os, sys
tree, base, tmp = sys.argv[1:4]
diff = []
for fn in sorted(os.listdir(tree)):
    p = os.path.join(tree, fn)
    if not os.path.isfile(p):
        continue
    q = os.path.join(base, fn)
    if not os.path.exists(q) or os.stat(p).st_ino != os.stat(q).st_ino:
        diff.append(fn)
open(os.path.join(tmp, 'files.txt'), 'w').write('\n'.join(diff) + ('\n' if diff else ''))
print('%d files differ from the base' % len(diff))
PY
    $H cmd "rmdir /s /q $B\\$NAME & mkdir $B\\$NAME\\ovr" > /dev/null 2>&1 || true
    if [ -s "$TMP/files.txt" ]; then
      tar cf - -C "$TREE" -T "$TMP/files.txt" | ssh "${O[@]}" "$WIN" "tar -xf - -C $W/$NAME/ovr"
    fi
    {
      printf '@echo off\r\nset B=%s\r\n' "$B"
      printf 'mkdir %%B%%\\%s\\Data\r\n' "$NAME"
      printf 'mklink /J %%B%%\\%s\\Data\\cddata %%B%%\\T0\\Data\\cddata >nul\r\n' "$NAME"
      printf 'for %%%%f in (%%B%%\\T0\\Data\\*) do mklink /H %%B%%\\%s\\Data\\%%%%~nxf %%%%f >nul\r\n' "$NAME"
      printf 'for %%%%f in (%%B%%\\%s\\ovr\\*) do (del %%B%%\\%s\\Data\\%%%%~nxf & move /y %%%%f %%B%%\\%s\\Data\\ >nul)\r\n' "$NAME" "$NAME" "$NAME"
      printf 'rmdir /s /q %%B%%\\%s\\ovr\r\n' "$NAME"
    } > "$TMP/mk.bat"
    $H push "$TMP/mk.bat" "aarval/mk_$NAME.bat"
    ssh "${O[@]}" "$WIN" "cmd /c $B\\mk_$NAME.bat" > /dev/null < /dev/null
    $H cmd "dir $B\\$NAME\\Data /b | find /c /v \"\""
    rm -rf "$TMP"
    ;;
  *) sed -n 2,12p "$0"; exit 2;;
esac
