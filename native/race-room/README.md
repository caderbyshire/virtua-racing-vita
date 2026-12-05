# VR Race Room

The room runs on a PC or Android phone and gives all eight Model 1 seats to racers. Each cabinet sends its own link-board update to the room once. The room forwards the original bytes to the other racers. The first cabinet still runs the arcade master board and handles the original race coordination.

## Host on local Wi-Fi

1. Download **[Windows Race Room](https://github.com/caderbyshire/virtua-racing-vita/releases/download/race-room-v0.3/vr-race-room-windows.zip)**, **[Linux Race Room](https://github.com/caderbyshire/virtua-racing-vita/releases/download/race-room-v0.3/vr-race-room-linux.tar.gz)** or the **[Android APK](https://github.com/caderbyshire/virtua-racing-vita/releases/download/race-room-v0.3/vr-race-room-android.apk)** from Race Room 0.3. The host needs no game ROMs.
2. On Windows or Linux, extract the archive and double-click **Open Race Room**. The first launch downloads a private, verified Java runtime from Eclipse Adoptium and needs internet access. On Android 8 or newer, install the APK, open **VR Race Room**, and allow installation from your chosen download app if Android asks.
3. Choose a room name and 2–8 seats, then press **Open race room**. If Windows asks about firewall access, allow your **private network**. On each Vita, choose **Multiplayer → Local Wi-Fi** and join the room by its name. The first racer must use a room-enabled client such as RC1.
4. Press **Start race** once at least two racers are ready, or wait for a full ready grid to start automatically. **Close room** finishes hosting.

The PC downloads are for 64-bit Intel or AMD computers. For a headless PC with Java 8 or later, run `java -jar vr-race-room.jar 8 19793 "FRIDAY GP"`. Press Enter to start early or Ctrl+C to close. The [standalone JAR](https://github.com/caderbyshire/virtua-racing-vita/releases/download/race-room-v0.3/vr-race-room.jar) also opens the desktop controls on a graphical computer with Java installed.

**Android updates.** The public app is signed by Craig Derbyshire. Its certificate SHA-256 is `e7df75ad4c9b0c2311ce1c4031cf3d99e07e13dc83835818ea7f2d5f6c684cdd`. If you installed a privately debug-signed Race Room, Android requires removing that test app before installing the public one.

## Internet races

Only share your home IP address with people you love and trust. You share it at your own risk. For public races, you can give out a hosted server’s address and join as a player yourself.

Open the room on your PC or Android device. For players on your Wi-Fi, use **Multiplayer → Local Wi-Fi** and join by room name. For a friend elsewhere, or a Vita on a phone hotspot, select **Show internet address** in the host app. This contacts ipify.org over HTTPS to look up the public IPv4 address. On the remote Vita, choose **Multiplayer → Internet** and enter the address and port shown, including the colon.

For a home-hosted room, forward **UDP 19793** on the home router to the PC or Android host’s **Local Wi-Fi** address, and allow that port through the host firewall. The displayed internet address assumes the same external port. If you forwarded a different external port, share that port instead. Test from another network to confirm the room is reachable. If your provider uses carrier-grade NAT or the host is behind a VPN, use a reachable host or gateway. You can keep playing locally if the address lookup is unavailable.

### Host a public race on a server

1. Choose a Linux virtual machine with a public IPv4 address. Oracle offers Always Free compute where capacity is available. DigitalOcean offers paid Basic Droplets. Both links open the provider’s own site. [Oracle Cloud Free Tier](https://www.oracle.com/cloud/free/) · [DigitalOcean Droplet pricing](https://www.digitalocean.com/pricing/droplets)
2. Install Java 8 or newer on the server and copy `vr-race-room.jar` there. Allow inbound **UDP 19793** in the provider’s network settings and the server’s firewall.
3. On the server, run `java -jar vr-race-room.jar 8 19793 "FRIDAY GP"` and keep it running during the race. Everyone, including you, chooses **Multiplayer → Internet** and enters the **server’s public IPv4 address** followed by `:19793`. Your home router needs no port forward for this setup.

## Use the same phone for tethering and hosting

Join the phone's hotspot from the Vita and open the Android room. The Vita can join the phone's hotspot address directly. Other players need an address reachable from their own networks. With a public IPv4 route to the room they can join it directly.

On a carrier connection behind NAT, the included gateway gives remote racers one public UDP entrance. It needs a reachable PC and a private route between that PC and the phone. One setup uses WireGuard with the phone initiating the tunnel.

1. Configure the PC and phone as WireGuard peers. For example, assign the PC `10.73.0.1` and the phone `10.73.0.2`. Set the phone peer's permitted network to `10.73.0.1/32` and the PC peer's to `10.73.0.2/32`. Point the phone at the PC's public WireGuard endpoint. A 25-second persistent keepalive on the phone can maintain a carrier NAT mapping. [WireGuard setup and keepalives](https://www.wireguard.com/quickstart/)
2. On the reachable PC run `java -jar vr-race-room.jar gateway 19793 10.73.0.2 19793`. The first port is the public game port and the last address and port select the phone room. Allow inbound traffic for that game port and the WireGuard endpoint. If the PC is behind a home router, it needs reachable port forwarding for both.
3. Open the phone's room. The local Vita joins the phone over the hotspot. Share the **PC's public IPv4 address and game port** with the remote racers. The gateway preserves a distinct return path for each remote racer and sends only to the configured room.

## Build

From the project root run `tools/build-race-room.sh`. The PC JAR and Android APK are written to `builds/race-room/`. For the PC JAR alone use `--pc-only` and set `JAVA_HOME` to a JDK 9 or later. The Android build uses SDK platform 35 and build-tools 35.0.0. Local APKs use a debug signing key. Set `VR_ROOM_KEYSTORE` for release signing. The room builds independently of the arcade ROMs.
