# RetroWrite on Linux, with an OS/2-style desktop

This repository holds RetroWrite 1.53, its native Linux port (`linux/`), and a setup
script that turns a fresh Ubuntu or Debian install into an OS/2 Warp–style desktop.

## Set up a laptop

1. Install Ubuntu 24.04 (any edition) and connect to the network.
2. In a terminal:

   ```
   sudo apt install git
   git clone https://github.com/wanax2/retrowrite.git
   cd retrowrite
   sudo bash setup-os2-desktop.sh
   ```

   The repository is private, so git asks for your GitHub username and a personal access
   token (github.com > Settings > Developer settings > Personal access tokens) as the password.
3. Reboot. At the login screen pick the **IceWM** session.

Options: `--autologin`, `--dpi 120` (larger text), `--no-vm`, `--no-dosbox`, `--user NAME`.
Run it again after `git pull` to rebuild RetroWrite with the latest changes.

## What it installs

- The Workplace desktop (IceWM in its Warp look, desktop objects, launch bar)
- RetroWrite, built from this source, with its OS/2 Desktop look (Games folder included)
- A web browser, Wi-Fi and sound icons, DOSBox
- **ArcaOS**: a desktop icon that runs your own ArcaOS ISO in VirtualBox, set up as Arca
  Noae recommends (one CPU, BIOS, IDE, PCnet network). Put the ISO in `~/ArcaOS` first.

## Other files

- `linux/README.md` - how the Linux port works and how to build it by hand
- `eeepc/build-eeepc-os.sh` - builds a bootable USB image for the Asus Eee PC 900 (run in WSL)
