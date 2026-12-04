# Build your own Vita copy

The release kit builds a Vita VPK on your own computer. You need your own authorised **vr.zip** arcade archive and **model1io.zip** I/O-board archive. They stay on your machine. The build checks the component ROM identities, translates the programs and prepares the audio and data locally. The first build also downloads the pinned upstream source.

## Windows 10 or 11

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

## Linux

Extract the tarball in a user-writable directory, open a terminal in **vita-tools**, and place your two archives in **roms/**. For the commands below use a directory without spaces for the build tree. The Vita transfer output itself supports spaces.

On Ubuntu or Debian install the host tools. On other distributions use their equivalent development packages. If your system has ImageMagick 6 the wrapper uses `convert`. ImageMagick 7 uses `magick`.

```sh
sudo apt update
sudo apt install build-essential clang cmake ninja-build git patch python3 pkg-config libfreetype6-dev zlib1g-dev imagemagick curl wget zip unzip bzip2 xz-utils
```

Install the Linux VitaSDK and its **sdl3** target package. In a fresh terminal set the variables again, or add the two exports to your shell profile. A quick check for the target package is `find "$VITASDK" -iname SDL3Config.cmake`. [Official VitaSDK setup](https://vitasdk.org/) · [Vita SDL3 package](https://github.com/vitasdk/packages/tree/master/sdl3)

```sh
export VITASDK=/usr/local/vitasdk
export PATH="$VITASDK/bin:$PATH"
# For a new installation, follow the VitaSDK bootstrap instructions first.
vdpm install sdl3
```

## Build and install

From the extracted kit root run the following command. The native host tools run recorded cabinet scenarios during code generation and can spend several minutes on a single line. The ARM build follows. The default is four build workers. Use `JOBS=2` before the command if memory is limited.

```sh
./tools/build-linked-release.sh
```

The script checks out Model 1 Recompilations at `557d63240b91b8768cd89f30f7039ed63053d61f`, applies the port changes and creates **builds/Vita transfer**. On Windows, open that output folder from Ubuntu with `explorer.exe "$(wslpath -w "$PWD/builds/Vita transfer")"`.

1. In VitaShell, connect by USB or FTP. Copy **data/virtua-racing/arcade/** from the output into **ux0:data/virtua-racing/arcade/**. The ten files belong directly inside that directory.
2. Copy **vr-linked-racing.vpk** to the Vita and install it in VitaShell. Launch **Virtua Racing Linked**. This candidate uses title ID **VRRC00001** and shares the existing settings directory with earlier builds.
3. For Vita3K, install the same private VPK and put the same arcade directory into the emulator’s **ux0/data/virtua-racing/**. Use a Vita3K profile with the system software and fonts already installed.

**Build troubleshooting.** A missing archive or bad ROM CRC identifies the input to check. A missing 93c45.bin refers to the factory EEPROM inside vr.zip. Failure to find SDL3 at CMake configure time usually means SDL3 was installed for the host instead of the Vita target. A startup identity mismatch calls for copying the VPK and the data folder from the same build. To retry after interruption, run the build command again.

## Optional dedicated Race Room

Java 8 or newer runs the desktop room on Windows or Linux. To build the JAR from the kit, point JAVA_HOME at a JDK 9 or newer and run `./tools/build-race-room.sh --pc-only` in Linux or WSL. With Android SDK platform 35 and Build Tools 35.0.0 installed, set ANDROID_HOME and run the same script without the flag to produce the Android APK. A local development APK is debug-signed; the maintainer can supply VR_ROOM_KEYSTORE to produce a release-signed APK. Neither host requires arcade data. [Race Room guide](native/race-room/README.md)

Keep your ROMs, region files, sample banks, screenshots of the game, generated C++ and private VPK out of public uploads. Use the source archive for sharing this port. The release is provided as-is and offers no individual support.
