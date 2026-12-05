# Virtua Racing Linked for PlayStation Vita

[Download 00.97 RC1](https://github.com/caderbyshire/virtua-racing-vita/releases/tag/v00.97-rc1) · [Watch one lap of each track (3:10, MP4)](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-three-laps.mp4) · [Build your VPK](BUILDING.md)

![PS Vita Edition title artwork showing two open-wheel cars on a coastal circuit](release/vita/title-screen.png)

A native PS Vita port of Sega AM2’s 1992 Model 1 arcade racer. Your computer translates your own arcade dump into ARM code for the handheld.

| Big Forest | Bay Bridge | Acropolis |
|:---:|:---:|:---:|
| [![Big Forest gameplay](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-big-forest.png)](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-big-forest.png) | [![Bay Bridge gameplay](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-bay-bridge.png)](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-bay-bridge.png) | [![Acropolis gameplay](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-acropolis.png)](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/vr-linked-rc1-acropolis.png) |

- Race solo or link **2–8 racers** on local Wi-Fi or through a reachable internet host. A dedicated PC or Android Race Room leaves all eight seats available.
- Choose **Locked 30**, **Unlocked** or **Enhanced GXM**. Enhanced GXM targets 60 FPS. Busy grids can run below that target.
- Drive with the original cabinet cameras, stereo sound and fully configurable controls.

**Start here.** Download the RC1 source kit and follow the build guide to make your personal copy from your own authorised `vr.zip` and `model1io.zip`. The illustrated driver’s manual covers installation, controls, display modes and multiplayer. You can read the PDF on your phone or open `MANUAL.html` from the extracted kit while you play. [RC1 downloads](https://github.com/caderbyshire/virtua-racing-vita/releases/tag/v00.97-rc1) · [Build guide](BUILDING.md) · [Driver’s manual (PDF)](https://github.com/caderbyshire/virtua-racing-vita/releases/download/v00.97-rc1/VR-Linked-Drivers-Manual.pdf) · [Credits and licences](CREDITS.md)

## Development

@caderbyshire directed the port, drove the physical OLED Vita tests and made the gameplay and release decisions. OpenAI Codex assisted with implementation, test automation, analysis and documentation. The credits identify the earlier projects and authors this work builds on.

## How the port works

The upstream Model 1 project supplies the machine model, static recompilation and arcade device implementations. The Vita build translates the V60 game program and the cabinet’s geometry, sound and input programs into code the handheld can run. It prepares sample banks and polygon data locally. Locked 30 and Unlocked use the software picture path. Enhanced GXM draws triangles on the Vita GPU. Graphics choices control presentation while the cabinet program runs the race, including car contact. Networked cabinets exchange the arcade link-board records over UDP. The renderer smooths the visible remote cars against their source cabinet frame numbers.

## What has been tested

- An OLED Vita hosted races with two through eight total cars against PC guests. Flying-lap presentation averaged 53.18 FPS at two, 51.59 at four and 44.47 at eight. The slowest measured 0.75-second window at eight was 29.30 FPS. The eight-car field spread out near the finish.
- Across three recorded courses the software replay matched 18,963 reference pictures, 16,521,753 stereo sample frames and 19,800 driving/input states. These checks cover the recorded routes; hardware triangle rendering and every possible collision are separate questions.
- A Vita3K cabinet and seven PC racers completed a lap through a test relay under simulated delay and loss. The Android Race Room was exercised in an Android emulator. Real phone hotspots, mobile networks and future public clients need their own tests.

## Compatibility

The Vita package also runs under Vita3K. Cross-play needs matching arcade data, build fingerprint, wire protocol and compatible room settings. An emulator runs the same Vita client. Future native Windows, Linux and Android releases can reuse the cabinet protocol. Windows and Linux are also build hosts for the Vita target. The Java Race Room is a standalone host application. A release on one platform does not certify every possible combination.

## After RC1

The next multiplayer milestone is a user-friendly relay for Windows, Linux and Android, with a short room code that players can share. A publicly reachable relay would let internet racers connect outward and keep their individual addresses out of the other players’ connection details. The operator would see the connecting addresses. RC1 already supports a reachable Race Room by IPv4 address and UDP port. There is no hosted public service or release date for the planned relay.

## Release and support

Read the [RC1 release notes](RELEASE-NOTES.md) for test scope and known limitations. This hobby release is provided as-is. No individual technical support, troubleshooting service or response to reports is offered. The manual includes self-service troubleshooting.

## Game content and attribution

The public kit contains port sources, tools, patches and original manual illustrations. Supply your own authorised copies of the arcade and I/O-board archives. The resulting VPK contains translated game code and prepared audio and belongs with your private build files. Publish the source kit only. This independent project is unaffiliated with Sega and Sony. [Credits](CREDITS.md) · [MIT licence for original contributions](LICENSE)
