# Virtua Racing Linked · 00.97 RC1

Build the original Model 1 arcade racer for your Vita using your own authorised vr.zip and model1io.zip. The public download contains the source and tools. The personal build produces the playable VPK and VitaShell data folder. [Build instructions](BUILDING.md) · [Illustrated driver’s manual](MANUAL.html)

- **Three display modes:** Locked 30, Unlocked and Enhanced GXM 60. Busy packs can run below target. The software path is the picture comparison reference.
- **Two to eight racers:** On shared Wi-Fi, create a room on one Vita and select its name on another. A room with eight places can start with two. Choose your racer and room names in Multiplayer.
- **Internet by address:** Connect to a reachable compatible host. A separate Windows/Linux Java or Android Race Room can forward game traffic and leave every driving seat available. RC1 supports IPv4 and a UDP port. The dedicated room defaults to 19793.
- **Analogue pedals:** Controls → Player 1 → Pedals → Right stick maps gradual throttle and brake to the stick. Shoulder controls remain available.
- **Original arcade behaviour:** Local steering and collision decisions run on the arcade cabinet tick. Rival smoothing affects their displayed position. Remote contact can look different across a delayed connection.
- **After RC1:** The next planned work is a user-friendly relay for Windows, Linux and Android with short room codes. RC1 already joins compatible relays by address. A public service and invite-code client updates have no announced date.

**Known performance limitation.** The arcade results screen uses software rendering. Older OLED tests recorded lower FPS there, and a dip has also been reported while waiting in multiplayer. The driving-lap figures apply to driving.

**Validation.** A fresh Linux source-kit build using the two local ROM archives completed, booted the resulting VPK under Vita3K and finished its automated race test. OLED hosting tests on the preceding multiplayer build covered two through eight total racers. Software replays matched 18,963 pictures and 16,521,753 stereo frames. Windows building via WSL 2 is documented and awaits an end-to-end Windows run. The final RC1 OLED soak is pending.

**Support.** This is a hobby release provided as-is. No individual technical support, troubleshooting service or response to reports is offered. The manual includes self-service troubleshooting.
