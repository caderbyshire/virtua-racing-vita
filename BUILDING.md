# Build your Vita game

1. Download the **[Windows ZIP](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1-r3/vr-vita-builder-windows-r3.zip)** or **[Linux archive](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1-r3/vr-vita-builder-linux-r3.tar.gz)**. Right-click it and choose **Extract All** (Windows) or **Extract Here** (Linux). Open the extracted `vita-tools` folder.
2. Open **roms**. Put your own authorised **vr.zip** and **model1io.zip** inside. Leave both files zipped.
3. Back in **vita-tools**, double-click **Build for Vita**. Windows may show the name as `Build for Vita.cmd`. The first build downloads the compiler. If your PC needs extra tools, the builder asks before installing them. Each of the six arcade checks shows its own percentage. The Vita compile then shows how many steps have finished.
4. When **Vita transfer** opens, copy **vr-linked-racing.vpk** to your Vita using VitaShell USB or FTP. Select the VPK in VitaShell and press **✕** to install. Launch **Virtua Racing Linked**. All ten arcade data files are already inside your personal VPK. Vita3K users can install the same file with **File → Install .zip, .vpk**.

**First launch on Windows.** On a 64-bit Intel or AMD PC with Windows 10/11, the builder uses Ubuntu through WSL 2. If prompted, approve the Windows installation, finish the Ubuntu username/password setup, restart if Windows asks, and open **Build for Vita** again. The Windows VPK build is awaiting a full run on a Windows PC with arcade data.

**Linux.** The packaged button is for 64-bit Intel/AMD desktops. Automatic package installation supports Ubuntu, Debian, Arch and Omarchy. If the desktop asks whether to run the launcher, choose **Run**. To keep the buttons and sources together, extract the whole archive before launching it.

**Finding the result.** Look in `vita-tools/builds/Vita transfer/`. If the build stops, the window shows the reason and the log is in `vita-tools/builds/build.log`. Fix the reported problem and open the same button again. Build inputs and the resulting VPK stay on your computer. Share the public builder with friends and keep your ROM archives and VPK private.

Want to host a race? The [Race Room guide](native/race-room/README.md) has separate PC and Android downloads. Hosting requires no arcade files.

## Manual build for developers

### Windows 10 or 11

Use **WSL 2 with Ubuntu** on an x86-64 PC. This uses the same Linux toolchain as the tested build. A Windows end-to-end run is pending.

1. Open PowerShell as administrator and run `wsl --install -d Ubuntu`. Restart Windows if prompted, open Ubuntu and complete its first-run setup. If WSL is already installed, `wsl -l -v` should show version 2 beside Ubuntu. [Microsoft installation guide](https://learn.microsoft.com/en-us/windows/wsl/install)
2. Download the source-kit tarball into your Windows Downloads folder. In Ubuntu, extract it in your Linux home directory. Substitute your Windows account folder for YOURNAME.
3. Copy your own two zipped archives into the kit’s roms folder. Continue with the Linux dependencies and build below.

```sh
cd ~
tar -xzf "/mnt/c/Users/YOURNAME/Downloads/virtua-racing-vita-tools.tar.gz"
cd vita-tools
cp "/mnt/c/Users/YOURNAME/Downloads/vr.zip" "/mnt/c/Users/YOURNAME/Downloads/model1io.zip" roms/
```

### Linux

Extract the tarball in a user-writable directory, open a terminal in **vita-tools**, and place your two archives in **roms/**. For the commands below use a directory without spaces for the build tree. The Vita transfer output itself supports spaces.

On Ubuntu or Debian install the host tools. On other distributions use their equivalent development packages. If your system has ImageMagick 6 the wrapper uses `convert`. ImageMagick 7 uses `magick`.

```sh
sudo apt update
sudo apt install build-essential clang cmake ninja-build git patch python3 pkg-config libfreetype6-dev zlib1g-dev imagemagick curl wget zip unzip bzip2 xz-utils
```

On Arch Linux and Omarchy the equivalent command is:

```sh
sudo pacman -S --needed base-devel clang cmake ninja git patch python pkgconf freetype2 zlib imagemagick curl wget zip unzip bzip2 xz
```

Install the Vita compiler and SDL3 for the Vita in this terminal. This example installs into your home folder. Keep the terminal open for the build. [VitaSDK installation guide](https://vitasdk.org/#installing)

```sh
export VITASDK="$HOME/vitasdk"
export PATH="$VITASDK/bin:$PATH"
git clone --depth 1 https://github.com/vitasdk/vdpm.git "$HOME/vdpm"
"$HOME/vdpm/bootstrap-vitasdk.sh"
vdpm install sdl3
```

From the `vita-tools` folder, run:

```sh
./tools/build-linked-release.sh
```

The first build downloads Model 1 Recompilations at `557d63240b91b8768cd89f30f7039ed63053d61f`. The result is `builds/Vita transfer/vr-linked-racing.vpk`. This candidate uses title ID `VRRC00001` and keeps settings in `ux0:data/virtua-racing/`.

A missing `93c45.bin` refers to the factory EEPROM inside your own `vr.zip`. A missing SDL3 CMake package means the Vita target library needs installing. If the game reports an identity mismatch, rebuild and reinstall the complete VPK. See the [Race Room guide](native/race-room/README.md) for its developer build instructions.
