#!/bin/bash
# build-eeepc-os.sh - builds "Eee Workplace", a lean 32-bit Debian 12 system for
# the Asus Eee PC 900/901/1000 series with a grey, 3D, OS/2-flavoured desktop
# (IceWM in its Warp-style look + desktop objects) and Firefox ESR.
#
# Run as root on any Debian/Ubuntu Linux, including WSL2 on Windows:
#     wsl -u root bash ./build-eeepc-os.sh
# Result: eeepc-os.img in the directory you ran it from. Write that file to a
# USB stick (2 GB or larger) with Rufus or balenaEtcher and boot the Eee PC
# from it (tap Esc at power-on for the boot menu).
#
# Login is automatic.  User: eee   Password: eee   (change it with: passwd)
#
# RetroWrite: if retrowrite-linux-src.tar.gz lies next to this script, it is compiled inside
# the image (32-bit, against the image's own libraries) and put on the desktop and in the menu.
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)

SUITE=${SUITE:-bookworm}
MIRROR=${MIRROR:-https://deb.debian.org/debian}
FLAVOUR=${FLAVOUR:-debian}            # "ubuntu" is only used for test builds
IMG_MB=${IMG_MB:-3000}                # grows to fill the stick/disk on first boot
OUT=${OUT:-$PWD/eeepc-os.img}
WORK=${WORK:-/var/tmp/eeepc-build}
USERNAME=${USERNAME:-eee}
PASSWORD=${PASSWORD:-eee}
TIMEZONE=${TIMEZONE:-America/New_York}
BG=${BG:-#4F6F8F}                     # desktop colour
EXTRA_CA_FILE=${EXTRA_CA_FILE:-}      # optional extra CA certificate (proxies)
RW_SRC=${RW_SRC:-$SCRIPT_DIR/retrowrite-linux-src.tar.gz}

say() { printf '\n\033[1m== %s\033[0m\n' "$*"; }
die() { echo "ERROR: $*" >&2; exit 1; }

[ "$(id -u)" = 0 ] || die "run this as root (in WSL: wsl -u root bash $0)"
command -v apt-get >/dev/null || die "needs a Debian/Ubuntu host (apt-get not found)"
losetup -f >/dev/null 2>&1 || die "loop devices are not available here (on Windows this needs WSL 2: wsl --set-default-version 2)"

if [ "$FLAVOUR" = debian ]; then
  COMPONENTS=main,contrib,non-free,non-free-firmware
  KERNEL=linux-image-686          # non-PAE: also boots the Celeron M in the Eee 900
  KEYRING=/usr/share/keyrings/debian-archive-keyring.gpg
  HOSTKEYPKG=debian-archive-keyring
else
  COMPONENTS=main,universe,restricted,multiverse
  KERNEL=linux-image-generic
  KEYRING=/usr/share/keyrings/ubuntu-archive-keyring.gpg
  HOSTKEYPKG=ubuntu-keyring
fi

say "Installing build tools on this machine"
export DEBIAN_FRONTEND=noninteractive
need=""
for p in debootstrap parted e2fsprogs "$HOSTKEYPKG" ca-certificates wget; do
  dpkg -s "$p" >/dev/null 2>&1 || need="$need $p"
done
if [ -n "$need" ]; then apt-get update -qq; apt-get install -y -qq $need; fi

ROOT=$WORK/root
IMG=$WORK/disk.img
PLOOP=""
cleanup() {
  local m
  for m in tmp/disk.img dev/pts dev proc sys; do
    if mountpoint -q "$ROOT/$m"; then umount -l "$ROOT/$m" || true; fi
  done
  if mountpoint -q "$ROOT"; then umount -l "$ROOT" || true; fi
  if [ -n "$PLOOP" ]; then losetup -d "$PLOOP" 2>/dev/null || true; fi
}
trap cleanup EXIT
cleanup; rm -rf "$WORK"; mkdir -p "$ROOT"

say "Creating a ${IMG_MB} MB disk image"
truncate -s "${IMG_MB}M" "$IMG"
parted -s "$IMG" mklabel msdos mkpart primary ext4 1MiB 100% set 1 boot on
PLOOP=$(losetup -f --show -o 1048576 --sizelimit $(( (IMG_MB - 1) * 1048576 )) "$IMG")
# conservative feature set so every GRUB and e2fsprogs version can read it
mkfs.ext4 -q -F -L EEE -O none,has_journal,ext_attr,resize_inode,dir_index,filetype,extent,flex_bg,sparse_super,large_file,huge_file,dir_nlink,extra_isize "$PLOOP"
UUID=$(blkid -s UUID -o value "$PLOOP")
mount "$PLOOP" "$ROOT"

say "Downloading the base system ($FLAVOUR $SUITE, i386)"
debootstrap --arch=i386 --variant=minbase --components="$COMPONENTS" \
  --keyring="$KEYRING" --include=ca-certificates "$SUITE" "$ROOT" "$MIRROR"

for m in dev dev/pts proc sys; do mount --bind "/$m" "$ROOT/$m"; done
cp -L /etc/resolv.conf "$ROOT/etc/resolv.conf" 2>/dev/null || true
in_root() {
  chroot "$ROOT" /usr/bin/env -i HOME=/root TERM="${TERM:-linux}" \
    PATH=/usr/sbin:/usr/bin:/sbin:/bin DEBIAN_FRONTEND=noninteractive LC_ALL=C \
    ${https_proxy:+https_proxy="$https_proxy"} ${http_proxy:+http_proxy="$http_proxy"} "$@"
}

if [ -n "$EXTRA_CA_FILE" ]; then
  cp "$EXTRA_CA_FILE" "$ROOT/usr/local/share/ca-certificates/build-extra.crt"
  in_root update-ca-certificates >/dev/null
fi

C=${COMPONENTS//,/ }
if [ "$FLAVOUR" = debian ]; then
cat > "$ROOT/etc/apt/sources.list" <<EOF
deb $MIRROR $SUITE $C
deb $MIRROR $SUITE-updates $C
deb https://security.debian.org/debian-security $SUITE-security $C
EOF
else
cat > "$ROOT/etc/apt/sources.list" <<EOF
deb $MIRROR $SUITE $C
deb $MIRROR $SUITE-updates $C
deb $MIRROR $SUITE-security $C
EOF
fi
cat > "$ROOT/etc/apt/apt.conf.d/90lean" <<'EOF'
APT::Install-Recommends "false";
APT::Install-Suggests "false";
EOF
printf '#!/bin/sh\nexit 101\n' > "$ROOT/usr/sbin/policy-rc.d"; chmod +x "$ROOT/usr/sbin/policy-rc.d"
echo eeepc > "$ROOT/etc/hostname"
printf '127.0.0.1 localhost\n127.0.1.1 eeepc\n' > "$ROOT/etc/hosts"
printf 'UUID=%s / ext4 noatime,commit=60,errors=remount-ro 0 1\ntmpfs /tmp tmpfs nosuid,nodev,size=25%% 0 0\n' "$UUID" > "$ROOT/etc/fstab"
mkdir -p "$ROOT/etc/initramfs-tools/conf.d"
echo RESUME=none > "$ROOT/etc/initramfs-tools/conf.d/resume"

say "Installing the system packages (this is the long part)"
in_root apt-get update -qq
in_root apt-get -y -qq dist-upgrade
REQUIRED="$KERNEL systemd-sysv libpam-systemd dbus dbus-user-session udev kmod initramfs-tools
 grub-pc-bin grub2-common grub-common locales sudo e2fsprogs parted fdisk rsync cloud-guest-utils
 iproute2 iputils-ping less nano acpid
 network-manager network-manager-gnome wpasupplicant
 xserver-xorg-core xserver-xorg-input-libinput xinit x11-xserver-utils x11-utils xfonts-base
 icewm pcmanfm xterm fonts-dejavu-core tango-icon-theme alsa-utils xdg-utils"
OPTIONAL="firefox-esr firefox xserver-xorg-video-vesa xserver-xorg-video-fbdev xserver-xorg-legacy
 firmware-misc-nonfree firmware-atheros firmware-realtek firmware-linux-free linux-firmware
 wireless-regdb iw rfkill zram-tools pulseaudio volumeicon-alsa gtk2-engines l3afpad leafpad
 gvfs fonts-liberation zstd wget pciutils usbutils"
# shellcheck disable=SC2086
in_root apt-get -y -qq install $REQUIRED
for p in $OPTIONAL; do
  in_root apt-get -y -qq install "$p" >/dev/null 2>&1 && echo "  + $p" || echo "  - $p (not available, skipped)"
done
BROWSER=""
for b in firefox-esr firefox; do [ -x "$ROOT/usr/bin/$b" ] && { BROWSER=$b; break; }; done
[ -n "$BROWSER" ] || die "no Firefox package could be installed for i386 from $SUITE"
EDITOR_BIN=nano; for e in l3afpad leafpad; do [ -x "$ROOT/usr/bin/$e" ] && EDITOR_BIN=$e; done

# ---- RetroWrite (optional)
RW_OK=0
if [ -f "$RW_SRC" ]; then
  say "Building RetroWrite inside the image (a few minutes)"
  pick() {  # installs the first of the given package names that exists, and prints it
    local p
    for p in "$@"; do
      if in_root apt-get -y -qq install "$p" >/dev/null 2>&1; then echo "$p"; return 0; fi
    done
    return 1
  }
  RW_BEFORE=$(in_root dpkg-query -W -f='${Package}\n' | sort -u)
  RW_BUILD=""
  for alt in "g++" "pkg-config" "libsdl2-dev" "libfreetype-dev libfreetype6-dev" "libfontconfig-dev libfontconfig1-dev" "libhunspell-dev"; do
    # shellcheck disable=SC2086
    if got=$(pick $alt); then RW_BUILD="$RW_BUILD $got"; else echo "  - not available: $alt"; fi
  done
  for p in hunspell-en-us fonts-liberation fonts-dejavu-core; do
    in_root apt-get -y -qq install "$p" >/dev/null 2>&1 || true
  done
  mkdir -p "$ROOT/usr/src"
  tar xzf "$RW_SRC" -C "$ROOT/usr/src"
  RW_JOBS=$(nproc); [ "$RW_JOBS" -gt 8 ] && RW_JOBS=8   # each compiler run wants a few hundred MB
  if in_root sh -c "cd /usr/src/retrowrite && JOBS=$RW_JOBS sh linux/build.sh > /usr/src/retrowrite-build.log 2>&1 && sh linux/install.sh"; then
    RW_OK=1
    # the libraries it runs with stay; the compiler and the headers go again
    RW_LIBS=$(in_root sh -c 'for f in $(ldd /usr/local/bin/retrowrite | awk "/=> \\//{print \$3}"); do dpkg -S "$f" 2>/dev/null || dpkg -S "/usr$f" 2>/dev/null; done | cut -d: -f1 | sort -u')
  else
    echo "  RetroWrite did not build, so the image is made without it. The end of the build log:"
    tail -15 "$ROOT/usr/src/retrowrite-build.log" 2>/dev/null || true
  fi
  rm -rf "$ROOT/usr/src/retrowrite" "$ROOT/usr/src/retrowrite-build.log"
  # everything this step brought in goes again, except what the program needs to run
  RW_NEW=$(comm -13 <(echo "$RW_BEFORE") <(in_root dpkg-query -W -f='${Package}\n' | sort -u) | tr '\n' ' ')
  # shellcheck disable=SC2086
  if [ -n "$RW_NEW" ]; then in_root apt-mark auto $RW_NEW >/dev/null 2>&1 || true; fi
  if [ "$RW_OK" = 1 ]; then
    # shellcheck disable=SC2086
    in_root apt-mark manual $RW_LIBS hunspell-en-us fonts-liberation fonts-dejavu-core >/dev/null 2>&1 || true
  fi
  in_root apt-get -y -qq -o APT::AutoRemove::RecommendsImportant=false -o APT::AutoRemove::SuggestsImportant=false autoremove --purge >/dev/null 2>&1 || true
  [ "$RW_OK" = 1 ] && echo "  RetroWrite installed" || true
else
  echo
  echo "(no $(basename "$RW_SRC") next to this script: RetroWrite is left out)"
fi

say "Configuring the system"
in_root ln -sf "/usr/share/zoneinfo/$TIMEZONE" /etc/localtime
echo "$TIMEZONE" > "$ROOT/etc/timezone"
echo 'en_US.UTF-8 UTF-8' > "$ROOT/etc/locale.gen"; in_root locale-gen >/dev/null
echo 'LANG=en_US.UTF-8' > "$ROOT/etc/default/locale"

# lean: logs in RAM, compressed swap in RAM, no swap file wearing out the SSD
mkdir -p "$ROOT/etc/systemd/journald.conf.d" "$ROOT/etc/sysctl.d"
printf '[Journal]\nStorage=volatile\nRuntimeMaxUse=8M\n' > "$ROOT/etc/systemd/journald.conf.d/lean.conf"
printf 'vm.swappiness=100\nvm.vfs_cache_pressure=60\n' > "$ROOT/etc/sysctl.d/60-eee.conf"
[ -f "$ROOT/etc/default/zramswap" ] && printf 'ALGO=lz4\nPERCENT=75\n' > "$ROOT/etc/default/zramswap"
cat > "$ROOT/etc/NetworkManager/NetworkManager.conf" <<'EOF'
[main]
plugins=keyfile
[device]
wifi.scan-rand-mac-address=no
EOF
mkdir -p "$ROOT/etc/NetworkManager/conf.d"; : > "$ROOT/etc/NetworkManager/conf.d/10-globally-managed-devices.conf"

# autologin on the first console, which then starts the desktop
mkdir -p "$ROOT/etc/systemd/system/getty@tty1.service.d"
cat > "$ROOT/etc/systemd/system/getty@tty1.service.d/autologin.conf" <<EOF
[Service]
ExecStart=
ExecStart=-/sbin/agetty --autologin $USERNAME --noclear %I \$TERM
EOF
[ -f "$ROOT/etc/X11/Xwrapper.config" ] && printf 'allowed_users=console\nneeds_root_rights=auto\n' > "$ROOT/etc/X11/Xwrapper.config"

cat > "$ROOT/usr/local/bin/web-browser" <<EOF
#!/bin/sh
exec $BROWSER "\$@"
EOF
cat > "$ROOT/usr/local/bin/text-editor" <<EOF
#!/bin/sh
command -v $EDITOR_BIN >/dev/null && [ "$EDITOR_BIN" != nano ] && exec $EDITOR_BIN "\$@"
exec xterm -T "Text Editor" -e nano "\$@"
EOF

# first boot: grow the system to fill whatever it was written to
cat > "$ROOT/usr/local/sbin/eee-firstboot" <<'EOF'
#!/bin/sh
SRC=$(findmnt -no SOURCE /)
DISK=/dev/$(lsblk -no PKNAME "$SRC")
PART=$(cat "/sys/class/block/${SRC##*/}/partition")
growpart "$DISK" "$PART"
resize2fs "$SRC"
update-grub
systemctl disable eee-firstboot.service
EOF
cat > "$ROOT/etc/systemd/system/eee-firstboot.service" <<'EOF'
[Unit]
Description=Grow the system to fill its disk (first boot only)
After=local-fs.target
[Service]
Type=oneshot
ExecStart=-/usr/local/sbin/eee-firstboot
[Install]
WantedBy=multi-user.target
EOF
in_root systemctl enable eee-firstboot.service >/dev/null 2>&1

# copy the running system from the USB stick onto the Eee PC's own drive
cat > "$ROOT/usr/local/sbin/eee-install" <<'EOF'
#!/bin/bash
[ "$(id -u)" = 0 ] || exec sudo "$0" "$@"
set -e
SRC=$(findmnt -no SOURCE /); SRCDISK=$(lsblk -no PKNAME "$SRC")
echo "Install Eee Workplace onto an internal drive"; echo
echo "Drives found (the one you booted from is not listed):"
lsblk -dno NAME,SIZE,MODEL -e 1,2,7,11,251,252,253,254 | grep -v "^$SRCDISK " || true
echo; read -rp "Drive to install on (for example sda), or Enter to cancel: " T
[ -n "$T" ] || exit 0
DEV=/dev/$T
[ -b "$DEV" ] || { echo "$DEV is not a drive"; exit 1; }
[ "$T" != "$SRCDISK" ] || { echo "That is the drive you are running from"; exit 1; }
read -rp "EVERYTHING on $DEV will be erased. Type YES to continue: " A
[ "$A" = YES ] || exit 0
for p in $(lsblk -lno NAME "$DEV" | tail -n +2); do umount "/dev/$p" 2>/dev/null || true; done
parted -s "$DEV" mklabel msdos mkpart primary ext4 1MiB 100% set 1 boot on
partprobe "$DEV"; sleep 3
P=$(lsblk -lnpo NAME "$DEV" | sed -n 2p)
mkfs.ext4 -q -F -L EEE "$P"
mkdir -p /mnt/target; mount "$P" /mnt/target
echo "Copying the system..."
rsync -aHAXx --info=progress2 / /mnt/target/
U=$(blkid -s UUID -o value "$P")
sed -i "s|^UUID=[^ ]*|UUID=$U|" /mnt/target/etc/fstab
for d in dev proc sys; do mount --bind /$d /mnt/target/$d; done
chroot /mnt/target grub-install --target=i386-pc "$DEV"
chroot /mnt/target update-grub
for d in sys proc dev; do umount /mnt/target/$d; done
umount /mnt/target
echo; echo "Done. Shut down, remove the USB stick and start the Eee PC."
read -rp "Press Enter to close. " _
EOF
chmod +x "$ROOT"/usr/local/bin/* "$ROOT"/usr/local/sbin/*

cat > "$ROOT/etc/default/grub" <<'EOF'
GRUB_DEFAULT=0
GRUB_TIMEOUT=2
GRUB_DISTRIBUTOR="Eee Workplace"
GRUB_CMDLINE_LINUX_DEFAULT="quiet loglevel=3"
GRUB_CMDLINE_LINUX=""
GRUB_DISABLE_OS_PROBER=true
EOF

# Firefox: fewer processes and no background chatter, for 1 GB of RAM
mkdir -p "$ROOT/etc/firefox/policies" "$ROOT/usr/lib/$BROWSER/distribution"
cat > "$ROOT/etc/firefox/policies/policies.json" <<'EOF'
{ "policies": {
  "DisableTelemetry": true, "DisableFirefoxStudies": true, "DisablePocket": true,
  "DontCheckDefaultBrowser": true, "NoDefaultBookmarks": true,
  "OverrideFirstRunPage": "", "OverridePostUpdatePage": "",
  "Homepage": { "URL": "about:blank", "StartPage": "homepage" },
  "ExtensionSettings": { "uBlock0@raymondhill.net": { "installation_mode": "normal_installed",
     "install_url": "https://addons.mozilla.org/firefox/downloads/latest/ublock-origin/latest.xpi" } },
  "Preferences": {
    "dom.ipc.processCount": { "Value": 1, "Status": "default" },
    "dom.ipc.processCount.webIsolated": { "Value": 1, "Status": "default" },
    "browser.tabs.unloadOnLowMemory": { "Value": true, "Status": "default" },
    "browser.sessionstore.interval": { "Value": 120000, "Status": "default" },
    "browser.cache.disk.capacity": { "Value": 131072, "Status": "default" },
    "browser.newtabpage.activity-stream.feeds.topsites": { "Value": false, "Status": "default" },
    "browser.uidensity": { "Value": 1, "Status": "default" },
    "browser.compactmode.show": { "Value": true, "Status": "default" },
    "general.smoothScroll": { "Value": false, "Status": "default" } } } }
EOF
cp "$ROOT/etc/firefox/policies/policies.json" "$ROOT/usr/lib/$BROWSER/distribution/policies.json"

say "Building the desktop"
T="$ROOT/usr/share/icewm/themes/Workplace"; mkdir -p "$T/taskbar"
xpm_face() {  # light-edge dark-edge, then ten 10-character rows ('#' is ink)
  local l=$1 d=$2 r; shift 2
  printf '"%s",\n' "$(printf "$l%.0s" $(seq 17))$d"
  for r in 1 2 3; do echo "\"$l                $d\","; done
  for r in "$@"; do echo "\"$l   ${r}   $d\","; done
  for r in 1 2 3; do echo "\"$l                $d\","; done
  printf '"%s",\n' "$(printf "$d%.0s" $(seq 18))"
}
xpm_button() {  # file, 1|2 faces (2 = normal above pressed, as the title bar wants), rows
  local f=$1 n=$2; shift 2
  { echo '/* XPM */'; echo 'static char *btn[] = {'; echo "\"18 $((18 * n)) 4 1\","
    echo '"  c #CCCCCC",'; echo '"w c #FFFFFF",'; echo '"d c #808080",'; echo '"# c #000000",'
    xpm_face w d "$@"
    if [ "$n" = 2 ]; then xpm_face d w "$@"; fi
    echo '"dddddddddddddddddd"};'; } > "$f"
}
xpm_button "$T/close.xpm" 2    "##      ##" " ##    ## " "  ##  ##  " "   ####   " "    ##    " "    ##    " "   ####   " "  ##  ##  " " ##    ## " "##      ##"
xpm_button "$T/maximize.xpm" 2 "##########" "##########" "#        #" "#        #" "#        #" "#        #" "#        #" "#        #" "#        #" "##########"
xpm_button "$T/restore.xpm" 2  "          " "          " "  ######  " "  ######  " "  #    #  " "  #    #  " "  #    #  " "  ######  " "          " "          "
xpm_button "$T/minimize.xpm" 2 "          " "          " "          " "   ####   " "   ####   " "   ####   " "   ####   " "          " "          " "          "
xpm_button "$T/taskbar/start.xpm" 1 "   ####   " " ######## " " ###  ### " "###    ###" "##      ##" "##      ##" "###    ###" " ###  ### " " ######## " "   ####   "
cp "$T/taskbar/start.xpm" "$T/taskbar/icewm.xpm"
cat > "$T/default.theme" <<'EOF'
ThemeDescription="Workplace - grey 3D desktop in the OS/2 Warp tradition"
ThemeAuthor="Eee Workplace build script"
Look=warp4
BorderSizeX=4
BorderSizeY=4
DlgBorderSizeX=3
DlgBorderSizeY=3
CornerSizeX=22
CornerSizeY=22
TitleBarHeight=20
TitleBarJustify=0
TitleButtonsLeft="s"
TitleButtonsRight="xmi"
TitleButtonsSupported="xmis"
TitleFontNameXft="DejaVu Sans:size=9:bold"
MenuFontNameXft="DejaVu Sans:size=9"
NormalTaskBarFontNameXft="DejaVu Sans:size=9"
ActiveTaskBarFontNameXft="DejaVu Sans:size=9:bold"
ToolButtonFontNameXft="DejaVu Sans:size=9"
ClockFontNameXft="DejaVu Sans:size=9"
StatusFontNameXft="DejaVu Sans:size=9"
ToolTipFontNameXft="DejaVu Sans:size=9"
ListBoxFontNameXft="DejaVu Sans:size=9"
QuickSwitchFontNameXft="DejaVu Sans:size=9"
ColorDialog="rgb:CC/CC/CC"
ColorNormalBorder="rgb:CC/CC/CC"
ColorActiveBorder="rgb:D8/D0/90"
ColorNormalTitleBar="rgb:80/80/80"
ColorNormalTitleBarText="rgb:CC/CC/CC"
ColorActiveTitleBar="rgb:00/00/80"
ColorActiveTitleBarText="rgb:FF/FF/FF"
ColorNormalTitleButton="rgb:CC/CC/CC"
ColorNormalTitleButtonText="rgb:00/00/00"
ColorNormalButton="rgb:CC/CC/CC"
ColorNormalButtonText="rgb:00/00/00"
ColorActiveButton="rgb:E0/E0/E0"
ColorActiveButtonText="rgb:00/00/00"
ColorToolButton="rgb:CC/CC/CC"
ColorToolButtonText="rgb:00/00/00"
ColorNormalMenu="rgb:CC/CC/CC"
ColorNormalMenuItemText="rgb:00/00/00"
ColorActiveMenuItem="rgb:80/80/80"
ColorActiveMenuItemText="rgb:FF/FF/FF"
ColorDisabledMenuItemText="rgb:80/80/80"
ColorDefaultTaskBar="rgb:CC/CC/CC"
ColorNormalTaskBarApp="rgb:CC/CC/CC"
ColorNormalTaskBarAppText="rgb:00/00/00"
ColorActiveTaskBarApp="rgb:E0/E0/E0"
ColorActiveTaskBarAppText="rgb:00/00/00"
ColorMinimizedTaskBarApp="rgb:B0/B0/B0"
ColorMinimizedTaskBarAppText="rgb:00/00/00"
ColorClock="rgb:CC/CC/CC"
ColorClockText="rgb:00/00/00"
ColorToolTip="rgb:FF/FF/C0"
ColorToolTipText="rgb:00/00/00"
ColorQuickSwitch="rgb:CC/CC/CC"
ColorQuickSwitchText="rgb:00/00/00"
ColorListBox="rgb:FF/FF/FF"
ColorListBoxText="rgb:00/00/00"
ColorListBoxSelection="rgb:80/80/80"
ColorListBoxSelectionText="rgb:FF/FF/FF"
ColorInput="rgb:FF/FF/FF"
ColorInputText="rgb:00/00/00"
ColorInputSelection="rgb:80/80/80"
ColorInputSelectionText="rgb:FF/FF/FF"
ColorScrollBar="rgb:B0/B0/B0"
ColorScrollBarSlider="rgb:CC/CC/CC"
ColorScrollBarButton="rgb:CC/CC/CC"
ColorScrollBarArrow="rgb:00/00/00"
EOF

I=/usr/share/icons/Tango
W="$ROOT/etc/skel/.icewm"; mkdir -p "$W"
cat > "$W/theme" <<'EOF'
Theme="Workplace/default.theme"
EOF
cat > "$W/preferences" <<EOF
TaskBarAtTop=1
TaskBarShowWorkspaces=0
TaskBarShowMailboxStatus=0
TaskBarShowNetStatus=0
TaskBarShowCPUStatus=1
TaskBarShowMEMStatus=0
TaskBarShowAPMStatus=1
TaskBarShowClock=1
TaskBarClockLeds=0
TimeFormat="%H:%M"
TaskBarShowWindowListMenu=1
TaskBarShowShowDesktopButton=0
ShowThemesMenu=0
ShowHelp=0
ShowSettingsMenu=0
ShowFocusModeMenu=0
ShowProgramsMenu=0
ClickToFocus=1
RaiseOnFocus=1
OpaqueMove=0
OpaqueResize=0
MenuMouseTracking=1
ShowMoveSizeStatus=1
WorkspaceNames=" Desktop "
DesktopBackgroundColor="$BG"
TerminalCommand="xterm"
LogoutCommand=""
ShutdownCommand="systemctl poweroff"
RebootCommand="systemctl reboot"
SuspendCommand="systemctl suspend"
IconPath="$I/32x32/apps:$I/32x32/devices:$I/32x32/places:$I/32x32/categories:$I/16x16/apps:$I/16x16/devices:$I/16x16/places:$I/16x16/categories:/usr/share/pixmaps:/usr/share/icons/hicolor/32x32/apps"
EOF
cat > "$W/menu" <<'EOF'
prog "Web Browser" web-browser web-browser
prog "Drives" drive-harddisk pcmanfm computer:///
prog "Home Folder" user-home pcmanfm
prog "Command Prompt" utilities-terminal xterm
prog "Text Editor" accessories-text-editor text-editor
separator
menu "System Setup" preferences-system {
  prog "Wi-Fi and Network Connections" network-wireless nm-connection-editor
  prog "Sound Mixer" audio-volume-high xterm -T "Sound Mixer" -e alsamixer
  prog "Update Software" system-software-update xterm -T "Update Software" -e sh -c "sudo apt update && sudo apt full-upgrade; echo; echo Finished - press Enter; read x"
  prog "Change Password" dialog-password xterm -T "Change Password" -e sh -c "passwd; echo; echo Press Enter; read x"
  prog "Install to Hard Disk" drive-harddisk xterm -T "Install to Hard Disk" -e sudo eee-install
}
EOF
cat > "$W/toolbar" <<'EOF'
prog "Web Browser" web-browser web-browser
prog "Drives" drive-harddisk pcmanfm computer:///
prog "Command Prompt" utilities-terminal xterm
EOF

cat > "$W/keys" <<'EOF'
key "Alt+Ctrl+t" xterm
key "Alt+Ctrl+b" web-browser
key "Alt+Ctrl+d" pcmanfm computer:///
EOF

S="$ROOT/etc/skel"
mkdir -p "$S/Desktop" "$S/.config/pcmanfm/default" "$S/.config/libfm" "$S/.config/gtk-3.0"
launcher() {  # file name icon command [terminal]
  printf '[Desktop Entry]\nType=Application\nName=%s\nIcon=%s\nExec=%s\nTerminal=%s\n' "$2" "$3" "$4" "${5:-false}" > "$S/Desktop/$1.desktop"
  chmod +x "$S/Desktop/$1.desktop"
}
launcher 1-browser "Web Browser" web-browser web-browser
launcher 2-drives "Drives" drive-harddisk "pcmanfm computer:///"
launcher 3-prompt "Command Prompt" utilities-terminal xterm
launcher 4-network "Wi-Fi Setup" network-wireless nm-connection-editor
launcher 5-install "Install to Hard Disk" system-installer "sudo eee-install" true
if [ "$RW_OK" = 1 ]; then
  RWI=/usr/local/share/pixmaps/retrowrite.png
  launcher 6-retrowrite "RetroWrite" "$RWI" retrowrite
  launcher 7-os2desk "OS/2 Desktop" "$RWI" "retrowrite --os2desk"
  { printf 'prog "RetroWrite" %s retrowrite\nprog "OS/2 Desktop" %s retrowrite --os2desk\n' "$RWI" "$RWI"; cat "$W/menu"; } > "$W/menu.new"
  mv "$W/menu.new" "$W/menu"
  printf 'prog "RetroWrite" %s retrowrite\n' "$RWI" >> "$W/toolbar"
  echo 'key "Alt+Ctrl+r" retrowrite' >> "$W/keys"
  # it opens filling the netbook's screen; Alt+Enter goes full screen
  mkdir -p "$S/.config/RetroWrite"
  printf '[RetroWrite]\nWinX=0\nWinY=24\nWinW=1000\nWinH=540\nMaximized=1\n' > "$S/.config/RetroWrite/RetroWrite.ini"
fi
cat > "$S/.config/pcmanfm/default/desktop-items-0.conf" <<EOF
[*]
wallpaper_mode=color
wallpaper_common=1
desktop_bg=$BG
desktop_fg=#ffffff
desktop_shadow=#000000
desktop_font=DejaVu Sans 9
show_wm_menu=1
sort=mtime;ascending;
show_documents=0
show_trash=1
show_mounts=1
EOF
cat > "$S/.config/pcmanfm/default/pcmanfm.conf" <<'EOF'
[config]
bm_open_method=0
[volume]
mount_on_startup=0
mount_removable=1
autorun=0
[ui]
always_show_tabs=0
win_width=620
win_height=400
side_pane_mode=hidden;places
view_mode=icon
show_statusbar=1
toolbar=navigation;
EOF
cat > "$S/.config/libfm/libfm.conf" <<'EOF'
[config]
single_click=0
use_trash=1
confirm_del=1
confirm_trash=1
quick_exec=1
terminal=xterm -e %s
thumbnail_local=1
thumbnail_max=1024
[ui]
big_icon_size=32
small_icon_size=16
pane_icon_size=16
thumbnail_size=96
EOF
cat > "$S/.gtkrc-2.0" <<'EOF'
gtk-theme-name="Raleigh"
gtk-icon-theme-name="Tango"
gtk-font-name="DejaVu Sans 9"
gtk-menu-images=0
gtk-button-images=0
EOF
cat > "$S/.config/gtk-3.0/settings.ini" <<'EOF'
[Settings]
gtk-icon-theme-name=Tango
gtk-font-name=DejaVu Sans 9
gtk-enable-animations=false
EOF
cat > "$S/.Xresources" <<'EOF'
*VT100*faceName: DejaVu Sans Mono
*VT100*faceSize: 10
*VT100*background: black
*VT100*foreground: grey80
*VT100*saveLines: 2000
XTerm*title: Command Prompt
UXTerm*title: Command Prompt
Xft.dpi: 96
Xft.antialias: 1
EOF
cat > "$S/.xinitrc" <<EOF
#!/bin/sh
xrdb -merge "\$HOME/.Xresources"
xsetroot -solid '$BG' -cursor_name left_ptr
xset s 600 600; xset dpms 600 900 1200
pcmanfm --desktop &
(sleep 3; nm-applet) &
command -v volumeicon >/dev/null && (sleep 4; volumeicon) &
exec icewm
EOF
chmod +x "$S/.xinitrc"
cat >> "$S/.profile" <<'EOF'

# start the desktop on the first console
if [ -z "$DISPLAY" ] && [ "$(tty)" = /dev/tty1 ]; then
  exec startx -- -nolisten tcp >"$HOME/.xsession.log" 2>&1
fi
EOF
cat >> "$S/.bashrc" <<'EOF'
PS1='[\w] '
alias dir='ls -l' cls=clear copy=cp move=mv del=rm md=mkdir rd=rmdir type=cat
EOF

in_root useradd -m -s /bin/bash -c "Eee User" "$USERNAME"
for g in sudo audio video plugdev netdev input; do
  in_root getent group "$g" >/dev/null && in_root usermod -aG "$g" "$USERNAME"
done
echo "$USERNAME:$PASSWORD" | in_root chpasswd
in_root passwd -l root >/dev/null

say "Making the image bootable"
KVER=$(ls "$ROOT/boot" | sed -n 's/^vmlinuz-//p' | sort -V | tail -1)
[ -n "$KVER" ] || die "no kernel was installed"
in_root update-initramfs -u -k "$KVER" >/dev/null
G="$ROOT/boot/grub"; mkdir -p "$G/i386-pc"
cp "$ROOT"/usr/lib/grub/i386-pc/*.mod "$ROOT"/usr/lib/grub/i386-pc/*.lst "$G/i386-pc/"
cat > "$G/grub.cfg" <<EOF
set timeout=2
set default=0
menuentry "Eee Workplace" {
  search --no-floppy --fs-uuid --set=root $UUID
  linux /boot/vmlinuz-$KVER root=UUID=$UUID ro quiet loglevel=3
  initrd /boot/initrd.img-$KVER
}
menuentry "Eee Workplace (text mode, for repairs)" {
  search --no-floppy --fs-uuid --set=root $UUID
  linux /boot/vmlinuz-$KVER root=UUID=$UUID ro systemd.unit=multi-user.target
  initrd /boot/initrd.img-$KVER
}
EOF
mkdir -p "$ROOT/tmp/grubimg"
printf 'search --no-floppy --fs-uuid --set=root %s\nset prefix=($root)/boot/grub\n' "$UUID" > "$ROOT/tmp/grubimg/early.cfg"
cp "$ROOT/usr/lib/grub/i386-pc/boot.img" "$ROOT/tmp/grubimg/"
in_root grub-mkimage -O i386-pc -o /tmp/grubimg/core.img -c /tmp/grubimg/early.cfg -p /boot/grub \
  biosdisk part_msdos ext2 search search_fs_uuid normal configfile linux
touch "$ROOT/tmp/disk.img"; mount --bind "$IMG" "$ROOT/tmp/disk.img"
echo '(hd0) /tmp/disk.img' > "$ROOT/tmp/grubimg/device.map"
SETUP=/usr/sbin/grub-bios-setup
[ -x "$ROOT$SETUP" ] || SETUP=/usr/lib/grub/i386-pc/grub-bios-setup
in_root "$SETUP" -d /tmp/grubimg -m /tmp/grubimg/device.map /tmp/disk.img
umount "$ROOT/tmp/disk.img"

say "Cleaning up"
in_root apt-get clean
rm -rf "$ROOT"/var/lib/apt/lists/* "$ROOT"/tmp/* "$ROOT/usr/sbin/policy-rc.d" "$ROOT/etc/resolv.conf"
rm -f "$ROOT/usr/local/share/ca-certificates/build-extra.crt"
ln -sf /run/NetworkManager/resolv.conf "$ROOT/etc/resolv.conf"
: > "$ROOT/etc/machine-id"
USED=$(du -sxm "$ROOT" | cut -f1)
cleanup; PLOOP=""; trap - EXIT

say "Saving the image"
cp --sparse=always "$IMG" "$OUT" 2>/dev/null || cp "$IMG" "$OUT"
rm -rf "$WORK"
echo
echo "Finished: $OUT  (${IMG_MB} MB image, ${USED} MB used, browser: $BROWSER, kernel: $KVER, RetroWrite: $([ "$RW_OK" = 1 ] && echo yes || echo no))"
echo "Write it to a USB stick with Rufus or balenaEtcher, then boot the Eee PC from it (Esc at power-on)."
