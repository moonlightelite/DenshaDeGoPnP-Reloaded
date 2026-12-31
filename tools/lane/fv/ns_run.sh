#!/bin/bash
# ns_run.sh CMD... : private user+mount namespace where the owner's ARM Data (and earlier layout work dirs) are hidden by empty tmpfs mounts
set -eu
exec unshare --user --map-root-user --mount sh -c '
mount -t tmpfs none /code/dgtyp3zzzz.tar/Data
for d in /code/pc_assets/hy_work/full_work/arm /code/pc_assets/aar_work/placement /code/pc_assets/ea_metadata /code/pc_assets/pk_work; do
  if [ -d "$d" ]; then mount -t tmpfs none "$d"; fi
done
exec "$@"' sh "$@"
