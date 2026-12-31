#!/bin/bash
# mac_vm_orig_remote.sh setup|fps [SECS]|status|stop|delete - runs ON THE MAC: drives the ORIGINAL game inside the Lima guest "orig"
# (Debian arm64 VM on Virtualization.framework; the armhf ELF runs under qemu-arm-static; Xvfb + Mesa llvmpipe armhf).
# Everything lives under $HOME/dgf_lab (lima-dist = limactl, lima = instance state and disk, home/Library/Caches/lima = image cache).
set -u
. "$(dirname "$0")/mac_env.sh"
export PATH=$DGF_LAB/lima-dist/bin:$PATH
export LIMA_HOME=$DGF_LAB/lima

guest_provision() {
    cat > "$DGF_LAB/tmp/guest_setup.sh" <<'EOF'
set -eu
sudo dpkg --add-architecture armhf
sudo apt-get update -qq
# qemu-user-static: the AArch32 emulation (Apple silicon has no AArch32; Debian's arm64 binfmt registration skips qemu-arm because
# it assumes the host can run armhf natively, so the game is started as `qemu-arm-static -L / ./dgf`, see orig_fps_run.sh).
# xvfb/xdotool/x11-utils/scrot: the private X display, input injection and screenshots. gcc-arm-linux-gnueabihf: builds the
# armhf eglSwapBuffers counter. The :armhf libraries are the ones the original links (libGLESv2/libEGL/openal/asound/...), with
# Mesa's armhf software rasteriser (llvmpipe) behind them.
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y -qq qemu-user-static xvfb xdotool x11-utils scrot \
    gcc-arm-linux-gnueabihf libc6-dev-armhf-cross \
    libgles2:armhf libegl1:armhf libopenal1:armhf libasound2t64:armhf libbsd0:armhf libmd0:armhf libstdc++6:armhf zlib1g:armhf \
    libgl1-mesa-dri:armhf libglx-mesa0:armhf libgbm1:armhf
mkdir -p ~/orig/libs
# the game links the dev names libGLESv2.so / libEGL.so, which only exist in -dev packages
ln -sf /usr/lib/arm-linux-gnueabihf/libGLESv2.so.2 ~/orig/libs/libGLESv2.so
ln -sf /usr/lib/arm-linux-gnueabihf/libEGL.so.1 ~/orig/libs/libEGL.so
sudo mkdir -p /var/lib/save
sudo chmod 777 /var/lib/save
echo "guest provisioned: $(uname -m), qemu $(qemu-arm-static --version | head -1)"
EOF
    limactl shell orig bash -s < "$DGF_LAB/tmp/guest_setup.sh"
}

case "${1:-}" in
    setup)
        if [ ! -x "$DGF_LAB/lima-dist/bin/limactl" ]; then
            tag=$(/usr/bin/curl -sI https://github.com/lima-vm/lima/releases/latest | tr -d '\r' | awk 'tolower($1)=="location:"{n=split($2,a,"/"); print a[n]}')
            [ -n "$tag" ] || { echo "cannot find the latest Lima release" >&2; exit 1; }
            echo "[vm] downloading Lima $tag"
            mkdir -p "$DGF_LAB/lima-dist" "$DGF_LAB/dl"
            /usr/bin/curl -fsSL -o "$DGF_LAB/dl/lima.tgz" "https://github.com/lima-vm/lima/releases/download/$tag/lima-${tag#v}-Darwin-arm64.tar.gz"
            /usr/bin/tar -xzf "$DGF_LAB/dl/lima.tgz" -C "$DGF_LAB/lima-dist"
            rm -f "$DGF_LAB/dl/lima.tgz"
        fi
        limactl --version
        if limactl list --quiet 2>/dev/null | grep -qx orig; then
            echo "[vm] instance orig exists"
            limactl start orig 2>&1 | tail -3
        else
            # vz = Apple Virtualization.framework (limactl is ad-hoc signed with the virtualization entitlement: no developer account,
            # no sudo). --mount-none: nothing of the Mac is shared into the guest. The portForwards rule ignores every guest port so
            # the guest's mDNS/LLMNR listeners are not forwarded onto the Mac.
            limactl start --name=orig --vm-type=vz --mount-none --cpus=8 --memory=8 --disk=30 --containerd=none --tty=false \
                --set '.portForwards = [{"guestPortRange": [1, 65535], "proto": "any", "ignore": true}]' template:debian 2>&1 | tail -5
        fi
        guest_provision
        limactl list
        ;;
    fps)
        SECS=${2:-90}
        limactl shell orig bash -c "USE_QEMU=1 GAME_DIR=\$HOME/orig SHIM=\$HOME/orig/port/libdgf_shim.so STUBS=\$HOME/orig/port/stubs EXTRA_LD=\$HOME/orig/libs CCARM=arm-linux-gnueabihf-gcc bash -s -- $SECS" < "$DGF_LAB/bin/orig_fps_run.sh"
        ;;
    status) limactl list;;
    stop)
        limactl stop orig
        limactl list
        ;;
    delete)
        limactl delete --force orig
        rm -rf "$DGF_LAB/home/Library/Caches/lima"
        limactl list
        ;;
    *) echo "usage: mac_vm_orig_remote.sh setup | fps [SECS] | status | stop | delete" >&2; exit 2;;
esac
