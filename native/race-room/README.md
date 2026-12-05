# VR Race Room

The room runs on a PC or Android phone and gives all eight Model 1 seats to racers. Each cabinet sends its own link-board update to the room once. The room forwards the original bytes to the other racers. The first cabinet still runs the arcade master board and handles the original race coordination.

## Host on local Wi-Fi

1. Download **[Windows Race Room](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-race-room-windows.zip)**, **[Linux Race Room](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-race-room-linux.tar.gz)** or the **[Android APK](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-race-room-android.apk)** from RC1. The host needs no game ROMs.
2. On Windows or Linux, extract the archive and double-click **Open Race Room**. The first launch downloads a private, verified Java runtime from Eclipse Adoptium and needs internet access. On Android 8 or newer, install the APK, open **VR Race Room**, and allow installation from your chosen download app if Android asks.
3. Choose a room name and 2–8 seats, then press **Open race room**. If Windows asks about firewall access, allow your **private network**. On each Vita, choose **Multiplayer → Local Wi-Fi** and join the room by its name. The first racer must use a room-enabled client such as RC1.
4. Press **Start race** once at least two racers are ready, or wait for a full ready grid to start automatically. **Close room** finishes hosting.

The PC downloads are for 64-bit Intel or AMD computers. For a headless PC with Java 8 or later, run `java -jar vr-race-room.jar 8 19793 "FRIDAY GP"`. Press Enter to start early or Ctrl+C to close. The optional standalone JAR also opens the desktop controls on a graphical computer with Java installed.

**Android updates.** The public app is signed by Craig Derbyshire. Its certificate SHA-256 is `e7df75ad4c9b0c2311ce1c4031cf3d99e07e13dc83835818ea7f2d5f6c684cdd`. If you installed a privately debug-signed Race Room, Android requires removing that test app before installing the public one.

## Internet races

Use **Join by address** with the host’s reachable IPv4 address and UDP port 19793. The address shown by the app is for the local network. A home router may need to forward UDP 19793 to the host. A mobile carrier may block incoming connections. On the same Wi-Fi, players can join by name.

## Use the same phone for tethering and hosting

Join the phone's hotspot from the Vita and open the Android room. The Vita can join the phone's hotspot address directly. Other players need an address reachable from their own networks. With a public IPv4 route to the room they can join it directly.

On a carrier connection behind NAT, the included gateway gives remote racers one public UDP entrance. It needs a reachable PC and a private route between that PC and the phone. One setup uses WireGuard with the phone initiating the tunnel.

1. Configure the PC and phone as WireGuard peers. For example, assign the PC `10.73.0.1` and the phone `10.73.0.2`. Set the phone peer's permitted network to `10.73.0.1/32` and the PC peer's to `10.73.0.2/32`. Point the phone at the PC's public WireGuard endpoint. A 25-second persistent keepalive on the phone can maintain a carrier NAT mapping. [WireGuard setup and keepalives](https://www.wireguard.com/quickstart/)
2. On the reachable PC run `java -jar vr-race-room.jar gateway 19793 10.73.0.2 19793`. The first port is the public game port and the last address and port select the phone room. Allow inbound traffic for that game port and the WireGuard endpoint. If the PC is behind a home router, it needs reachable port forwarding for both.
3. Open the phone's room. The local Vita joins the phone over the hotspot. Share the **PC's public IPv4 address and game port** with the remote racers. The gateway preserves a distinct return path for each remote racer and sends only to the configured room.

## Build

From the project root run `tools/build-race-room.sh`. The PC JAR and Android APK are written to `builds/race-room/`. For the PC JAR alone use `--pc-only` and set `JAVA_HOME` to a JDK 9 or later. The Android build uses SDK platform 35 and build-tools 35.0.0. Local APKs use a debug signing key. Set `VR_ROOM_KEYSTORE` for release signing. The room builds independently of the arcade ROMs.
