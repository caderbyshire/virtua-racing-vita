# Virtua Racing Linked for PlayStation Vita

[Download for Windows, Linux, Android and PS Vita](https://github.com/caderbyshire/virtua-racing-vita/releases/tag/linked-cross-platform-2026-12-07-credits) · [Project credits](CREDITS.md) · [Watch one lap of each track (3:10, MP4)](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-three-laps.mp4) · [Build your VPK](BUILDING.md)

![PS Vita Edition title artwork showing two open-wheel cars on a coastal circuit](release/vita/title-screen.png)

A native PS Vita port of Sega AM2’s 1992 Model 1 arcade racer. Your computer translates your own arcade dump into ARM code for the handheld.

With RC2, the PS Vita port is feature-complete. Future Vita updates will focus on bug fixes.

| Big Forest | Bay Bridge | Acropolis |
|:---:|:---:|:---:|
| [![Big Forest gameplay](release/vita/screenshots/vr-linked-rc1-big-forest.png)](release/vita/screenshots/vr-linked-rc1-big-forest.png) | [![Bay Bridge gameplay](release/vita/screenshots/vr-linked-rc1-bay-bridge.png)](release/vita/screenshots/vr-linked-rc1-bay-bridge.png) | [![Acropolis gameplay](release/vita/screenshots/vr-linked-rc1-acropolis.png)](release/vita/screenshots/vr-linked-rc1-acropolis.png) |

- Race solo or link **2–8 racers** on local Wi-Fi or through a reachable internet host. A dedicated PC or Android Race Room leaves all eight seats available.
- Choose **Locked 30**, **Unlocked** or **Enhanced GXM**. Enhanced GXM draws the cars and track at panel resolution and targets 60 FPS. Busy grids can run below that target.
- Drive with the original cabinet cameras, stereo sound and fully configurable controls.

**Build your copy.** Extract the [Windows builder](https://github.com/caderbyshire/virtua-racing-vita/releases/download/linked-cross-platform-2026-12-07-credits/VR-Linked-PS-Vita-Builder-Windows.zip) or [Linux builder](https://github.com/caderbyshire/virtua-racing-vita/releases/download/linked-cross-platform-2026-12-07-credits/VR-Linked-PS-Vita-Builder-Linux.tar.gz). Put your own authorised `vr.zip` and `model1io.zip` in **roms** and double-click **Build for Vita**. Copy the single VPK to your Vita and install it with VitaShell. [Build and install guide](BUILDING.md) · [Driver’s manual (PDF)](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc2/VR-Linked-Drivers-Manual-RC2.pdf) · [Download Race Room 0.3 for Windows, Linux or Android](https://github.com/caderbyshire/virtua-racing-vita/releases/tag/race-room-v0.3) · [Race Room setup](native/race-room/README.md)

## Development

@caderbyshire directed the port, drove the physical OLED Vita tests and made the gameplay and release decisions. OpenAI Codex assisted with implementation, test automation, analysis and documentation. The credits identify the earlier projects and authors this work builds on.

## How the port works

The upstream Model 1 project supplies the machine model, static recompilation and arcade device implementations. The Vita build translates the V60 game program and the cabinet’s geometry, sound and input programs into code the handheld can run. It prepares sample banks and polygon data locally. Locked 30 and Unlocked use the software picture path. Enhanced GXM draws triangles on the Vita GPU. Graphics choices control presentation while the cabinet program runs the race, including car contact. Networked cabinets exchange the arcade link-board records over UDP. The renderer smooths the visible remote cars against their source cabinet frame numbers.

## What has been tested

- On the same physical OLED Vita, Big Forest averaged **58.76 FPS driving** with panel-resolution GXM and **58.91 FPS** with the installed RC1 revision 2. Each manual run measured 600 driving intervals with arcade car detail and draw distance. The starting grid averaged 59.15 and 58.60 FPS respectively. [Compare the same frame in Vita3K](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc2/vr-linked-rc2-render-comparison.png)
- In an eight-car close-pack test with a Vita3K host using software OpenGL, a matched section of Big Forest averaged 59.6 FPS in RC1 revision 3 and 49.3 FPS in RC2. Eight-player RC2 timing on a physical Vita is still pending.
- In earlier tests, an OLED Vita hosted races with two through eight total cars against PC guests. Flying-lap presentation averaged 53.18 FPS at two, 51.59 at four and 44.47 at eight. The slowest measured 0.75-second window at eight was 29.30 FPS. The eight-car field spread out near the finish.
- Across three recorded courses the software replay matched 18,963 reference pictures, 16,521,753 stereo sample frames and 19,800 driving/input states. These checks cover the recorded routes; hardware triangle rendering and every possible collision are separate questions.
- A Vita3K cabinet and seven PC racers completed a lap through a test relay under simulated delay and loss. The Android Race Room was exercised in an Android emulator. A physical Vita on a phone hotspot joined a home PC Race Room over the internet. Hosting on a phone over mobile data and future public clients need their own tests.

## Compatibility

The Vita package also runs under Vita3K. Cross-play needs matching arcade data, build fingerprint, wire protocol and compatible room settings. An emulator runs the same Vita client. Future native Windows, Linux and Android releases can reuse the cabinet protocol. Windows and Linux are also build hosts for the Vita target. The Java Race Room is a standalone host application. A release on one platform does not certify every possible combination.

## Multiplayer roadmap

The next multiplayer milestone is a user-friendly relay for Windows, Linux and Android, with a short room code that players can share. A publicly reachable relay would let internet racers connect outward and keep their individual addresses out of the other players’ connection details. The operator would see the connecting addresses. The Vita port supports a reachable Race Room by IPv4 address and UDP port. There is no hosted public service or release date for the planned relay.

## Release and support

Read the [release notes](RELEASE-NOTES.md) for test scope and known limitations. This hobby release is provided as-is. No individual technical support, troubleshooting service or response to reports is offered. The manual includes self-service troubleshooting.

## Game content and attribution

The public kit contains port sources, tools, patches and original manual illustrations. Supply your own authorised copies of the arcade and I/O-board archives. The resulting VPK contains translated game code and prepared audio and belongs with your private build files. Publish the source kit only. This independent project is unaffiliated with Sega and Sony. [Credits](CREDITS.md) · [MIT licence for original contributions](LICENSE)
