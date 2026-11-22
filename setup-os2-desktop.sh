#!/bin/bash
# setup-os2-desktop.sh - turns a freshly installed Debian or Ubuntu into an OS/2-flavoured
# system: a grey, 3D Workplace-style desktop (IceWM in its Warp look, desktop objects, a
# launch bar), RetroWrite built from source, DOSBox for DOS programs, and a virtual machine
# set up for a real copy of ArcaOS.
#
# 1. Install Ubuntu 24.04 or Debian 12/13 from its own installer (any edition; a minimal or
#    server install is enough). Create your user there and get the network working.
# 2. Get RetroWrite's source: either the whole tree (a clone of the retrowrite repository,
#    with this script at its top) or retrowrite-linux-src.tar.gz next to this script. Run:
#        sudo bash setup-os2-desktop.sh
# 3. Reboot. Log in; the session is called "IceWM".
#
# Options:  --user NAME    the account to set up (default: the one that ran sudo)
#           --autologin    log that account in at power-on without asking for the password
#           --dpi N        text size (96 = normal, 120 = larger; default: by the screen)
#           --no-vm        leave out the ArcaOS virtual machine (VirtualBox)
#           --no-dosbox    leave out DOSBox
# It can be run again at any time, for instance with a newer retrowrite-linux-src.tar.gz.
set -euo pipefail
SCRIPT_DIR=$(cd "$(dirname "$0")" && pwd)
TARGET_USER=${SUDO_USER:-}
AUTOLOGIN=0
DPI=""
WITH_VM=1
WITH_DOSBOX=1
RW_SRC=${RW_SRC:-$SCRIPT_DIR/retrowrite-linux-src.tar.gz}
BG=${BG:-#4F6F8F}
while [ $# -gt 0 ]; do
  case "$1" in
    --user) TARGET_USER=$2; shift ;;
    --autologin) AUTOLOGIN=1 ;;
    --dpi) DPI=$2; shift ;;
    --no-vm) WITH_VM=0 ;;
    --no-dosbox) WITH_DOSBOX=0 ;;
    -h|--help) sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'; exit 0 ;;
    *) echo "unknown option: $1" >&2; exit 2 ;;
  esac
  shift
done

say() { printf '\n\033[1m== %s\033[0m\n' "$*"; }
die() { echo "ERROR: $*" >&2; exit 1; }
[ "$(id -u)" = 0 ] || die "run this with sudo:  sudo bash $0"
command -v apt-get >/dev/null || die "this needs Debian or Ubuntu (apt-get not found)"
[ -n "$TARGET_USER" ] && [ "$TARGET_USER" != root ] || die "which account? run it with sudo from that account, or add --user NAME"
getent passwd "$TARGET_USER" >/dev/null || die "there is no user called $TARGET_USER"
HOME_DIR=$(getent passwd "$TARGET_USER" | cut -d: -f6)
[ -d "$HOME_DIR" ] || die "$TARGET_USER has no home folder ($HOME_DIR)"
. /etc/os-release
export DEBIAN_FRONTEND=noninteractive
# only what is named (and what it needs): "recommended" extras would drag in a whole GNOME desktop
INST="apt-get -y -qq --no-install-recommends -o Dpkg::Options::=--force-confold install"
have() { dpkg -s "$1" >/dev/null 2>&1; }
try() {  # installs each package that exists; says which were not available
  local p
  for p in "$@"; do
    if have "$p"; then continue; fi
    if $INST "$p" >/dev/null 2>&1; then echo "  + $p"; else echo "  - $p (not available here, skipped)"; fi
  done
}
pick() {  # installs the first of the given names that exists, and prints it
  local p
  for p in "$@"; do
    if have "$p" || $INST "$p" >/dev/null 2>&1; then echo "$p"; return 0; fi
  done
  return 1
}

say "Installing the desktop's packages on $PRETTY_NAME"
apt-get update -qq || echo "  (could not refresh the package lists; going on with what is there)"
# shellcheck disable=SC2086
$INST xserver-xorg xinit x11-xserver-utils x11-utils xfonts-base \
  icewm pcmanfm xterm fonts-dejavu-core fonts-liberation tango-icon-theme \
  network-manager network-manager-gnome wpasupplicant alsa-utils xdg-utils sudo dbus-x11 >/dev/null
try xserver-xorg-input-libinput xserver-xorg-video-fbdev xserver-xorg-video-vesa libgl1-mesa-dri gtk2-engines gvfs gvfs-backends udisks2 \
    policykit-1 polkitd lxpolkit pipewire-pulse wireplumber pulseaudio-utils volumeicon-alsa brightnessctl \
    l3afpad leafpad hunspell-en-us zip unzip bluez blueman
# a browser: Debian has Firefox ESR; Ubuntu's Firefox comes through snap
if ! command -v firefox-esr >/dev/null && ! command -v firefox >/dev/null; then
  if ! $INST firefox-esr >/dev/null 2>&1; then
    $INST firefox >/dev/null 2>&1 || echo "  - no Firefox package could be installed now (on Ubuntu: sudo snap install firefox)"
  fi
fi
if [ "$WITH_DOSBOX" = 1 ]; then try dosbox; fi
# ArcaOS runs under VirtualBox (Arca Noae lists KVM/QEMU as incompatible). Ubuntu has it in
# multiverse; elsewhere it comes from virtualbox.org.
if [ "$WITH_VM" = 1 ]; then try virtualbox virtualbox-qt virtualbox-dkms; fi

# ---- a login screen, unless the system already has one
DM=""
for d in gdm3 sddm lightdm lxdm xdm; do if have "$d"; then DM=$d; break; fi; done
if [ -z "$DM" ]; then
  say "Adding a login screen (LightDM)"
  $INST lightdm lightdm-gtk-greeter libpam-systemd >/dev/null
  DM=lightdm
  systemctl enable lightdm >/dev/null 2>&1 || true
  systemctl set-default graphical.target >/dev/null 2>&1 || true
fi
if [ "$DM" = lightdm ]; then
  mkdir -p /etc/lightdm/lightdm.conf.d
  {
    echo "[Seat:*]"
    echo "user-session=icewm-session"
    echo "greeter-hide-users=false"
    if [ "$AUTOLOGIN" = 1 ]; then echo "autologin-user=$TARGET_USER"; echo "autologin-user-timeout=0"; fi
  } > /etc/lightdm/lightdm.conf.d/50-os2-desktop.conf
  mkdir -p /etc/lightdm/lightdm-gtk-greeter.conf.d
  printf '[greeter]\nbackground=%s\ntheme-name=Raleigh\nicon-theme-name=Tango\nfont-name=DejaVu Sans 10\n' "$BG" \
    > /etc/lightdm/lightdm-gtk-greeter.conf.d/50-os2-desktop.conf
  if [ "$AUTOLOGIN" = 1 ]; then groupadd -f autologin; usermod -aG autologin "$TARGET_USER" || true; fi
elif [ "$AUTOLOGIN" = 1 ]; then
  echo "  (--autologin is only set up for LightDM; this system uses $DM - set it in that login screen's settings)"
fi
# the session this account gets by default, whatever the login screen
mkdir -p /var/lib/AccountsService/users
ACC=/var/lib/AccountsService/users/$TARGET_USER
if [ -f "$ACC" ]; then
  sed -i '/^\(X\)\{0,1\}Session=/d' "$ACC"
  grep -q '^\[User\]' "$ACC" || echo "[User]" >> "$ACC"
  sed -i 's/^\[User\]$/[User]\nSession=icewm-session\nXSession=icewm-session/' "$ACC"
else
  printf '[User]\nSession=icewm-session\nXSession=icewm-session\nSystemAccount=false\n' > "$ACC"
fi
# Ubuntu Server hands the network to systemd-networkd; the desktop's network icon talks to NetworkManager
if [ -d /etc/netplan ] && ! grep -rqs 'renderer: *NetworkManager' /etc/netplan 2>/dev/null; then
  printf 'network:\n  version: 2\n  renderer: NetworkManager\n' > /etc/netplan/90-os2-desktop-networkmanager.yaml
  chmod 600 /etc/netplan/90-os2-desktop-networkmanager.yaml
  echo "  the network is handed to NetworkManager from the next start (Wi-Fi: the icon by the clock)"
fi
systemctl enable NetworkManager >/dev/null 2>&1 || true
# tap to click and natural two-finger scrolling on the touchpad
mkdir -p /etc/X11/xorg.conf.d
cat > /etc/X11/xorg.conf.d/40-touchpad.conf <<'EOF'
Section "InputClass"
    Identifier "touchpad: tap to click"
    MatchIsTouchpad "on"
    Driver "libinput"
    Option "Tapping" "on"
EndSection
EOF
for g in audio video plugdev netdev input vboxusers; do
  if getent group "$g" >/dev/null; then usermod -aG "$g" "$TARGET_USER" || true; fi
done

# ---- RetroWrite
RW_OK=0
if command -v retrowrite >/dev/null; then RW_OK=1; fi
RW_TREE=""
if [ -f "$SCRIPT_DIR/linux/build.sh" ] && [ -d "$SCRIPT_DIR/src" ]; then RW_TREE=$SCRIPT_DIR; fi  # run from a checkout
if [ -n "$RW_TREE" ] || [ -f "$RW_SRC" ]; then
  say "Building RetroWrite (a few minutes)"
  for alt in "g++" "pkg-config" "libsdl2-dev" "libfreetype-dev libfreetype6-dev" "libfontconfig-dev libfontconfig1-dev" "libhunspell-dev"; do
    # shellcheck disable=SC2086
    pick $alt >/dev/null || echo "  - not available: $alt"
  done
  rm -rf /usr/local/src/retrowrite
  mkdir -p /usr/local/src
  if [ -n "$RW_TREE" ]; then
    mkdir -p /usr/local/src/retrowrite
    (cd "$RW_TREE" && tar cf - --exclude=./build --exclude=./.git --exclude=./amber --exclude=./tests \
       --exclude=./tools --exclude=./res/amberpro.zip .) | tar xf - -C /usr/local/src/retrowrite
  else
    tar xzf "$RW_SRC" -C /usr/local/src
  fi
  JOBS=$(nproc); [ "$JOBS" -gt 8 ] && JOBS=8
  if (cd /usr/local/src/retrowrite && JOBS=$JOBS sh linux/build.sh > /usr/local/src/retrowrite-build.log 2>&1 && sh linux/install.sh >/dev/null); then
    RW_OK=1
    echo "  RetroWrite installed (its source stays in /usr/local/src/retrowrite)"
  else
    echo "  RetroWrite did not build. The end of /usr/local/src/retrowrite-build.log:"
    tail -15 /usr/local/src/retrowrite-build.log || true
  fi
else
  echo
  echo "(no RetroWrite source found - no source tree around this script and no $(basename "$RW_SRC") - so it is not built)"
fi

say "Building the desktop"
# ---- helper commands
cat > /usr/local/bin/web-browser <<'EOF'
#!/bin/sh
for b in firefox-esr firefox epiphany-browser chromium x-www-browser; do
  if command -v "$b" >/dev/null 2>&1; then exec "$b" "$@"; fi
done
exec xmessage -center "No web browser is installed. In a Command Prompt:  sudo apt install firefox-esr   (Ubuntu: sudo snap install firefox)"
EOF
cat > /usr/local/bin/text-editor <<'EOF'
#!/bin/sh
for e in l3afpad leafpad mousepad gedit; do
  if command -v "$e" >/dev/null 2>&1; then exec "$e" "$@"; fi
done
exec xterm -T "Text Editor" -e nano "$@"
EOF
cat > /usr/local/bin/os2-volume <<'EOF'
#!/bin/sh
# os2-volume up|down|mute  (the keyboard's volume keys)
if command -v pactl >/dev/null 2>&1 && pactl info >/dev/null 2>&1; then
  case "$1" in
    up) pactl set-sink-volume @DEFAULT_SINK@ +5% ;;
    down) pactl set-sink-volume @DEFAULT_SINK@ -5% ;;
    mute) pactl set-sink-mute @DEFAULT_SINK@ toggle ;;
  esac
else
  case "$1" in
    up) amixer -q set Master 5%+ unmute ;;
    down) amixer -q set Master 5%- ;;
    mute) amixer -q set Master toggle ;;
  esac
fi
EOF
if [ "$WITH_VM" = 1 ]; then
cat > /usr/local/bin/arcaos-vm <<'EOF'
#!/bin/bash
# arcaos-vm - runs a real copy of ArcaOS (OS/2) in a window, as a VirtualBox virtual machine,
# set up the way Arca Noae's VirtualBox guide asks: one processor, BIOS (no EFI), IDE disks,
# a PCnet network card and AC'97 sound.
#
# First time: copy your ArcaOS installation ISO into ~/ArcaOS and start this. The machine is
# created with an empty virtual disk and boots from the ISO so you can install. After that it
# boots from the disk; "arcaos-vm --cd" boots from the ISO again, "arcaos-vm --settings" opens
# VirtualBox to change anything.
DIR=${ARCAOS_DIR:-$HOME/ArcaOS}
VM=ArcaOS
mkdir -p "$DIR"
CONF=$DIR/vm.conf
if [ ! -f "$CONF" ]; then
  cat > "$CONF" <<'C'
# ArcaOS virtual machine settings (read by arcaos-vm when it first creates the machine;
# afterwards change them in VirtualBox: arcaos-vm --settings)
MEM=1024          # memory in MB (Arca Noae recommends 1024 or more)
DISK_GB=16        # size of the virtual hard disk
SOUND=ac97        # ac97, sb16 or none
C
fi
MEM=1024; DISK_GB=16; SOUND=ac97
. "$CONF"
tell() { if [ -n "$DISPLAY" ] && command -v xmessage >/dev/null; then xmessage -center "$1"; else echo "$1"; fi; }
command -v VBoxManage >/dev/null || { tell "VirtualBox is not installed. In a Command Prompt:
  sudo apt install virtualbox virtualbox-qt
(or get it from virtualbox.org), then log out and in again."; exit 1; }
if [ "$1" = "--settings" ]; then exec virtualbox; fi
ISO=$(ls "$DIR"/*.iso "$DIR"/*.ISO 2>/dev/null | head -1)
if ! VBoxManage showvminfo "$VM" >/dev/null 2>&1; then
  if [ -z "$ISO" ]; then
    tell "Copy your ArcaOS installation ISO into $DIR and start this again.
(ArcaOS is a commercial system: the ISO comes from your Arca Noae account.)"
    exit 1
  fi
  OST=ArcaOS
  VBoxManage list ostypes | grep -q "^ID: *ArcaOS" || OST=OS2eCS
  VBoxManage createvm --name "$VM" --ostype "$OST" --basefolder "$DIR" --register >/dev/null || { tell "Could not create the virtual machine."; exit 1; }
  VBoxManage modifyvm "$VM" --memory "$MEM" --cpus 1 --firmware bios --acpi on --ioapic on \
    --vram 32 --graphicscontroller vboxvga --nic1 nat --nictype1 Am79C973 --mouse ps2
  case "$SOUND" in
    ac97|sb16) VBoxManage modifyvm "$VM" --audio-driver default --audio-controller "$SOUND" --audio-enabled on >/dev/null 2>&1 ||
               VBoxManage modifyvm "$VM" --audio pulse --audiocontroller "$SOUND" >/dev/null 2>&1 ;;
  esac
  VBoxManage createmedium disk --filename "$DIR/$VM/$VM.vdi" --size $((DISK_GB * 1024)) >/dev/null
  VBoxManage storagectl "$VM" --name IDE --add ide --controller PIIX4
  VBoxManage storageattach "$VM" --storagectl IDE --port 0 --device 0 --type hdd --medium "$DIR/$VM/$VM.vdi"
  VBoxManage storageattach "$VM" --storagectl IDE --port 1 --device 0 --type dvddrive --medium "$ISO"
  VBoxManage modifyvm "$VM" --boot1 dvd --boot2 disk --boot3 none --boot4 none
elif [ "$1" = "--cd" ]; then
  [ -n "$ISO" ] && VBoxManage storageattach "$VM" --storagectl IDE --port 1 --device 0 --type dvddrive --medium "$ISO"
  VBoxManage modifyvm "$VM" --boot1 dvd --boot2 disk
else
  VBoxManage modifyvm "$VM" --boot1 disk --boot2 dvd 2>/dev/null   # installed: start from the disk
fi
exec VBoxManage startvm "$VM" --type gui
EOF
fi
chmod +x /usr/local/bin/web-browser /usr/local/bin/text-editor /usr/local/bin/os2-volume
[ -f /usr/local/bin/arcaos-vm ] && chmod +x /usr/local/bin/arcaos-vm

# ---- the window theme: IceWM's own Warp-style look, with these colours and button faces
T=/usr/share/icewm/themes/Workplace
mkdir -p "$T/taskbar"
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
ThemeAuthor="setup-os2-desktop.sh"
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

# ---- text size: a 1920x1080 panel on a 12-inch laptop needs larger text than a 1366x768 one
if [ -z "$DPI" ]; then
  DPI=96
  for m in /sys/class/drm/card*-eDP-*/modes /sys/class/drm/card*-LVDS-*/modes; do
    [ -f "$m" ] || continue
    W=$(head -1 "$m" | cut -dx -f1)
    if [ "${W:-0}" -ge 2560 ] 2>/dev/null; then DPI=144; elif [ "${W:-0}" -ge 1920 ] 2>/dev/null; then DPI=120; fi
    break
  done
fi

# ---- the account's settings (built in a staging folder, then copied into the home folder and /etc/skel)
S=$(mktemp -d)
W="$S/.icewm"
I=/usr/share/icons/Tango
mkdir -p "$W" "$S/Desktop" "$S/.config/pcmanfm/default" "$S/.config/libfm" "$S/.config/gtk-3.0"
echo 'Theme="Workplace/default.theme"' > "$W/theme"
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
IconPath="$I/32x32/apps:$I/32x32/devices:$I/32x32/places:$I/32x32/categories:$I/16x16/apps:$I/16x16/devices:$I/16x16/places:$I/16x16/categories:/usr/share/pixmaps:/usr/share/icons/hicolor/32x32/apps:/usr/local/share/pixmaps"
EOF
RWI=/usr/local/share/pixmaps/retrowrite.png
{
  if [ "$RW_OK" = 1 ]; then
    echo "prog \"OS/2 Desktop\" $RWI retrowrite --os2desk"
    echo "prog \"RetroWrite\" $RWI retrowrite"
  fi
  [ -x /usr/local/bin/arcaos-vm ] && echo 'prog "ArcaOS (real OS/2)" computer arcaos-vm'
  command -v dosbox >/dev/null && echo 'prog "DOS Window (DOSBox)" utilities-terminal dosbox'
  cat <<'EOF'
separator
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
}
EOF
} > "$W/menu"
{
  [ "$RW_OK" = 1 ] && echo "prog \"OS/2 Desktop\" $RWI retrowrite --os2desk"
  cat <<'EOF'
prog "Web Browser" web-browser web-browser
prog "Drives" drive-harddisk pcmanfm computer:///
prog "Command Prompt" utilities-terminal xterm
EOF
} > "$W/toolbar"
cat > "$W/keys" <<'EOF'
key "Alt+Ctrl+t" xterm
key "Alt+Ctrl+b" web-browser
key "Alt+Ctrl+d" pcmanfm computer:///
key "Alt+Ctrl+r" retrowrite
key "Alt+Ctrl+o" retrowrite --os2desk
key "XF86AudioRaiseVolume" os2-volume up
key "XF86AudioLowerVolume" os2-volume down
key "XF86AudioMute" os2-volume mute
key "XF86MonBrightnessUp" brightnessctl -q set +10%
key "XF86MonBrightnessDown" brightnessctl -q set 10%-
EOF
# what starts with the session: the desktop's objects, the network and volume icons
cat > "$W/startup" <<EOF
#!/bin/sh
[ -f "\$HOME/.Xresources" ] && xrdb -merge "\$HOME/.Xresources"
xsetroot -solid '$BG' -cursor_name left_ptr
pcmanfm --desktop &
(sleep 2; nm-applet) >/dev/null 2>&1 &
command -v lxpolkit >/dev/null && lxpolkit >/dev/null 2>&1 &
command -v volumeicon >/dev/null && (sleep 3; volumeicon) >/dev/null 2>&1 &
command -v blueman-applet >/dev/null && (sleep 4; blueman-applet) >/dev/null 2>&1 &
EOF
chmod +x "$W/startup"
launcher() {  # file name icon command [terminal]
  printf '[Desktop Entry]\nType=Application\nName=%s\nIcon=%s\nExec=%s\nTerminal=%s\n' "$2" "$3" "$4" "${5:-false}" > "$S/Desktop/$1.desktop"
  chmod +x "$S/Desktop/$1.desktop"
}
launcher 1-browser "Web Browser" web-browser web-browser
launcher 2-drives "Drives" drive-harddisk "pcmanfm computer:///"
launcher 3-prompt "Command Prompt" utilities-terminal xterm
launcher 4-network "Wi-Fi Setup" network-wireless nm-connection-editor
if [ "$RW_OK" = 1 ]; then
  launcher 5-os2desk "OS/2 Desktop" "$RWI" "retrowrite --os2desk"
  launcher 6-retrowrite "RetroWrite" "$RWI" retrowrite
fi
[ -x /usr/local/bin/arcaos-vm ] && launcher 7-arcaos "ArcaOS" computer arcaos-vm
command -v dosbox >/dev/null && launcher 8-dosbox "DOS Window" utilities-terminal dosbox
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
cat > "$S/.Xresources" <<EOF
*VT100*faceName: DejaVu Sans Mono
*VT100*faceSize: 10
*VT100*background: black
*VT100*foreground: grey80
*VT100*saveLines: 2000
XTerm*title: Command Prompt
UXTerm*title: Command Prompt
Xft.dpi: $DPI
Xft.antialias: 1
EOF
if [ "$RW_OK" = 1 ] && [ ! -f "$HOME_DIR/.config/RetroWrite/RetroWrite.ini" ]; then
  mkdir -p "$S/.config/RetroWrite"
  printf '[RetroWrite]\nWinX=0\nWinY=24\nWinW=1000\nWinH=540\nMaximized=1\n' > "$S/.config/RetroWrite/RetroWrite.ini"
fi
# the OS/2-style prompt and the DOS command names in the terminal (added once)
add_shell_bits() {
  local rc=$1
  touch "$rc"
  if ! grep -q 'os2-desktop: prompt' "$rc"; then
    cat >> "$rc" <<'EOF'

# os2-desktop: prompt and DOS-style command names
PS1='[\w] '
alias dir='ls -l' cls=clear copy=cp move=mv del=rm md=mkdir rd=rmdir type=cat
EOF
  fi
}
install_settings() {  # into a home folder (or /etc/skel)
  local dest=$1 owner=$2
  if [ -d "$dest/.icewm" ] && [ ! -f "$dest/.icewm/.os2-desktop" ]; then mv "$dest/.icewm" "$dest/.icewm.before-os2-desktop.$$"; fi
  mkdir -p "$dest"
  local f
  for f in "$S"/.[!.]* "$S"/*; do   # item by item: the folder itself keeps its owner and permissions
    [ -e "$f" ] && cp -a "$f" "$dest/"
  done
  touch "$dest/.icewm/.os2-desktop"
  add_shell_bits "$dest/.bashrc"
  if [ -n "$owner" ]; then
    chown -R "$owner:" "$dest/.icewm" "$dest/Desktop" "$dest/.config" "$dest/.gtkrc-2.0" "$dest/.Xresources" "$dest/.bashrc"
  fi
}
install_settings "$HOME_DIR" "$TARGET_USER"
install_settings /etc/skel ""
if [ "$WITH_VM" = 1 ]; then
  mkdir -p "$HOME_DIR/ArcaOS"
  cat > "$HOME_DIR/ArcaOS/READ ME.txt" <<'EOF'
ArcaOS in a window
==================
1. Copy your ArcaOS installation ISO (from your Arca Noae account) into this folder.
2. Open "ArcaOS" on the desktop. The first start creates a VirtualBox machine and boots it
   from the ISO: install ArcaOS onto the virtual hard disk it offers (a file inside this
   folder; nothing on the real disk is touched).
3. After that, "ArcaOS" starts the installed system.

The right-hand Ctrl key gives the mouse back to the desktop; right Ctrl+F is full screen.
vm.conf has the memory, disk size and sound used when the machine is first created; to
change them afterwards, in a Command Prompt:  arcaos-vm --settings   (opens VirtualBox).
To boot from the ISO again:  arcaos-vm --cd
EOF
  chown -R "$TARGET_USER:" "$HOME_DIR/ArcaOS"
fi
rm -rf "$S"

say "Finished"
echo "Set up for:   $TARGET_USER   (text size: $DPI dpi, login screen: $DM)"
echo "RetroWrite:   $([ "$RW_OK" = 1 ] && echo installed || echo "not installed")"
echo "Reboot now (sudo reboot). At the login screen the session is \"IceWM\"; it is this account's default."
