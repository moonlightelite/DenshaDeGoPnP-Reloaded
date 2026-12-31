#!/bin/bash
# compose.sh TAG ARMLIST LOCALDIR
# The Windows variant tree $WIN_ROOT\fx\trees\TAG\Data = a copy of $WIN_ROOT\fx\trees\PACK\Data (the pack-built tree, pushed once), then the files named in ARMLIST (one name per line, a
# local file, or "-") copied from the lane's ARM Data ($WIN_ROOT\Data), then every *.aar of LOCALDIR (or "-") pushed over it (the hybrid archives of mk_abl.py).
# Touches $FX/abl/TAG.ready when the tree is complete.  Environment: see win_fx.sh.
set -eu
H=${WIN_H:?}; HOST=${WIN_HOST:?}; KEY=${WIN_SSH_KEY:?}; R=${WIN_ROOT:?}; FXW=${FX:?}
TAG=$1; LIST=$2; LOCAL=${3:--}
O=(-i "$KEY" -o IdentitiesOnly=yes -o BatchMode=yes)
T="$R\\fx\\trees"
$H cmd "rmdir /s /q $T\\$TAG" > /dev/null 2>&1 || true
timeout 900 ssh "${O[@]}" "$HOST" "robocopy $T\\PACK\\Data $T\\$TAG\\Data /E /NFL /NDL /NJH /NJS /NP /MT:2" < /dev/null > /dev/null || true
if [ "$LIST" != "-" ]; then
  B=$(mktemp -p "$FXW/tmp")
  { printf '%s\r\n' '@echo off'; while read -r f; do [ -n "$f" ] && printf '%s\r\n' "copy /y $R\\Data\\$f $T\\$TAG\\Data\\$f > nul"; done < "$LIST"; } > "$B"
  $H push "$B" fx/compose_$TAG.bat
  timeout 900 ssh "${O[@]}" "$HOST" "$R\\fx\\compose_$TAG.bat" < /dev/null > /dev/null
  rm -f "$B"
fi
if [ "$LOCAL" != "-" ]; then
  RS=$(echo "$R" | sed 's#\\#/#g')
  for f in "$LOCAL"/*.aar; do scp -q "${O[@]}" "$f" "$HOST:$RS/fx/trees/$TAG/Data/$(basename "$f")"; done
fi
echo "variant $TAG: $($H cmd "dir /s /a-d /b $T\\$TAG\\Data" | wc -l) files"
mkdir -p "$FXW/abl" && touch "$FXW/abl/$TAG.ready"
