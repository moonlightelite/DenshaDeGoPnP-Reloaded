#!/bin/bash
# push_win.sh TAG DIR : DIR (a complete Data tree; mp4 and the state files left out) as C:\Users\<user>\densha\fvtrees\TAG\Data on the Windows PC
set -eu
source /code/pc_assets/aar_work/val/winenv.sh
TAG=$1; DIR=$2
O=(-i "$WIN_SSH_KEY" -o IdentitiesOnly=yes -o BatchMode=yes)
$WIN_H cmd "rmdir /s /q $WIN_ROOT\\fvtrees\\$TAG" > /dev/null 2>&1 || true
$WIN_H cmd "mkdir $WIN_ROOT\\fvtrees\\$TAG\\Data" > /dev/null 2>&1 || true
tar cf - -C $DIR --exclude='*.mp4' --exclude='.pc_assets_*' --exclude='*.part' . | ssh "${O[@]}" "$WIN_HOST" "tar -xf - -C C:/Users/<user>/densha/fvtrees/$TAG/Data" && echo "win $TAG ok"
$WIN_H cmd "dir /s /a-d /b $WIN_ROOT\\fvtrees\\$TAG\\Data" | wc -l
