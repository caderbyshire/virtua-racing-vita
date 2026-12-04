# VR Race Room

The room runs on a PC or Android phone and gives all eight Model 1 seats to racers. Each cabinet sends its own link-board update to the room once. The room forwards the original bytes to the other racers. The first cabinet still runs the arcade master board and handles the original race coordination.

## Start a room

- **Android** — Install `vr-race-room.apk`, open **VR Race Room**, choose a room name and capacity (2–8), and tap **Open race room**. The app shows its local IPv4 addresses and keeps the room open while another app is in front. Tap **Start race** when at least two connected racers are ready or let it start when full. Tap **Close room** when finished.
- **PC** — With Java 8 or later, run `java -jar vr-race-room.jar 8`. Replace `8` with the desired field size from 2 to 8. An optional second argument selects the UDP port. A third sets the advertised room name, for example `java -jar vr-race-room.jar 8 19793 "FRIDAY GP"`. Press Enter after two or more racers are ready to start early. Ctrl+C closes the room.

Join first with the room-enabled Vita build **Virtua Racing Linked**, or a PC game built with the room-client patch. Existing compatible games can then fill the other seven seats. On one network, select **RACE ROOM** in the LAN browser. Across networks, use **Join by address** with the room's reachable IPv4 address and UDP port, normally 19793. The room starts automatically when full and ready. If the first cabinet leaves, the arcade link ends and the room opens a new grid.

## Use the same phone for tethering and hosting

Join the phone's hotspot from the Vita and open the Android room. The Vita can join the phone's hotspot address directly. Other players need an address reachable from their own networks. With a public IPv4 route to the room they can join it directly.

On a carrier connection behind NAT, the included gateway gives remote racers one public UDP entrance. It needs a reachable PC and a private route between that PC and the phone. One setup uses WireGuard with the phone initiating the tunnel.

1. Configure the PC and phone as WireGuard peers. For example, assign the PC `10.73.0.1` and the phone `10.73.0.2`. Set the phone peer's permitted network to `10.73.0.1/32` and the PC peer's to `10.73.0.2/32`. Point the phone at the PC's public WireGuard endpoint. A 25-second persistent keepalive on the phone can maintain a carrier NAT mapping. [WireGuard setup and keepalives](https://www.wireguard.com/quickstart/)
2. On the reachable PC run `java -jar vr-race-room.jar gateway 19793 10.73.0.2 19793`. The first port is the public game port and the last address and port select the phone room. Allow inbound traffic for that game port and the WireGuard endpoint. If the PC is behind a home router, it needs reachable port forwarding for both.
3. Open the phone's room. The local Vita joins the phone over the hotspot. Share the **PC's public IPv4 address and game port** with the remote racers. The gateway preserves a distinct return path for each remote racer and sends only to the configured room.

## Build

From the project root run `tools/build-race-room.sh`. The PC JAR and Android APK are written to `builds/race-room/`. For the PC JAR alone use `--pc-only` and set `JAVA_HOME` to a JDK 9 or later. The Android build uses SDK platform 35 and build-tools 35.0.0. Local APKs use a debug signing key. Set `VR_ROOM_KEYSTORE` for release signing. The room builds independently of the arcade ROMs.
