# Virtua Racing Linked · 00.97 RC1

Build the original Model 1 arcade racer for your Vita using your own authorised vr.zip and model1io.zip. The public download contains the source and tools. The click-to-build kits generate one personal VPK containing the matching arcade data. Install this file in VitaShell or Vita3K. [Build instructions](BUILDING.md) · [Illustrated driver’s manual](MANUAL.html)

## RC1 revision 3 · Linked results freeze

A linked cabinet could freeze after the results screen when the arcade program returned to its demo. Revision 3 includes the three missing V60 callbacks for this sequence. A linked Vita3K race reached the results and returned to the demo. The callbacks also matched the V60 interpreter through all 131 calls. The three-course software replay with the hotfix V60 code matched all 18,963 pictures and 16,521,753 stereo sample frames byte-for-byte.

To update, extract the revision 3 builder into a fresh folder, put your own `vr.zip` and `model1io.zip` in `roms`, then run **Build for Vita**. Install the resulting `vr-linked-racing.vpk` over RC1 in VitaShell. You can keep your existing Race Room.

Blue flicker was also seen in the PC Vita3K Vulkan window after a linked race. That display issue remains open.

## RC1 features

- **Three display modes:** Locked 30, Unlocked and Enhanced GXM 60. Busy packs can run below target. The software path is the picture comparison reference.
- **Two to eight racers:** On shared Wi-Fi, create a room on one Vita and select its name on another. A room with eight places can start with two. Choose your racer and room names in Multiplayer.
- **Internet by address:** Connect to a reachable compatible host. A separate Windows/Linux Java or Android Race Room can forward game traffic and leave every driving seat available. RC1 supports IPv4 and a UDP port. The dedicated room defaults to 19793.
- **Analogue pedals:** Controls → Player 1 → Pedals → Right stick maps gradual throttle and brake to the stick. Shoulder controls remain available.
- **Original arcade behaviour:** Local steering and collision decisions run on the arcade cabinet tick. Rival smoothing affects their displayed position. Remote contact can look different across a delayed connection.
- **After RC1:** The next planned work is a user-friendly relay for Windows, Linux and Android with short room codes. RC1 already joins compatible relays by address. A public service and invite-code client updates have no announced date.

**Known performance limitation.** The arcade results screen uses software rendering. Older OLED tests recorded lower FPS there, and a dip has also been reported while waiting in multiplayer. The driving-lap figures apply to driving.

**Validation.** The maintainer drove the final 00.97 RC1 on an OLED Vita and approved it for release. Earlier OLED hosting tests covered two through eight total racers. A fresh Linux build from the two local ROM archives booted in Vita3K and completed its automated race test. Software replays matched 18,963 pictures and 16,521,753 stereo frames. The click-to-build Linux kit booted and drove in a fresh Vita3K profile using only the VPK. Windows launcher checks exercised the WSL command handoff and the desktop Race Room window. A full Windows/WSL game build with authorised arcade files is pending. The signed Android room opened and closed successfully on an Android 11 emulator.

**Support.** This is a hobby release provided as-is. No individual technical support, troubleshooting service or response to reports is offered. The manual includes self-service troubleshooting.
