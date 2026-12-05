#!/bin/sh
set -eu
ref=$(realpath "$1")
shift
cd "$(dirname "$(realpath "$0")")/.."
python3 tools/apply-arcade-patches.py "$ref" \
    reference/eight-cabinet.patch reference/championship-recorder.patch reference/geometry-rounding.patch \
    reference/vita-arcade.patch reference/vita-link.patch reference/racing-performance.patch \
    reference/vita-frame-timing.patch reference/vita-native-tgp.patch reference/vita-native-raster.patch \
    reference/vita-tile-spans.patch reference/vita-frame-capture.patch reference/vita-prepared-audio.patch \
    reference/vita-sound-program.patch reference/vita-mesh-reuse.patch reference/vita-io-program.patch \
    reference/vita-backdrop-cache.patch reference/vita-backdrop-worker.patch reference/vita-sound-worker.patch \
    reference/vita-race-capture.patch reference/vita-raster-edges.patch reference/vita-mesh-clipping.patch \
    reference/vita-geometry-wait.patch reference/vita-ram-words.patch reference/vita-race-stack-and-scene.patch \
    reference/vita-gxm-racing.patch reference/vita-v60-instructions.patch reference/vita-geometry-repeat.patch reference/vita-cabinet-io.patch reference/vita-racing-geometry.patch reference/vita-cabinet-tiles.patch reference/vita-frame-ownership.patch reference/vita-matrix-stream.patch reference/vita-car-corners.patch \
    reference/vita-cpu-hud.patch reference/vita-rival-motion.patch reference/vita-static-program.patch reference/vita-race-backdrop.patch reference/vita-mesh-transform.patch reference/vita-race-math.patch reference/vita-static-sound.patch reference/vita-road-contact.patch reference/vita-raster-rows.patch reference/vita-object-records.patch reference/vita-race-memory.patch reference/vita-race-bands.patch reference/vita-drive-force.patch reference/vita-face-light.patch reference/vita-clip-planes.patch reference/vita-cold-start.patch reference/vita-raster-workers.patch reference/vita-cabinet-projection.patch reference/vita-cabinet-lighting.patch reference/vita-view-commands.patch reference/vita-sound-timers.patch reference/vita-cabinet-depth.patch reference/vita-course-select-sound.patch reference/vita-course-select-tiles.patch reference/vita-sound-render-overlap.patch reference/vita-indexed-models.patch reference/vita-model-visibility.patch reference/vita-display-list-pairs.patch reference/vita-model-draw-program.patch reference/vita-stationary-lighting.patch reference/vita-sound-catchup.patch reference/vita-packed-vertices.patch reference/vita-grid-models.patch reference/vita-project-ranges.patch reference/vita-light-scales.patch reference/vita-attract-workers.patch reference/vita-inside-faces.patch reference/vita-results-workers.patch reference/vita-demo-hud-cost.patch reference/vita-depth-sort.patch reference/vita-face-layout.patch reference/vita-record-pose.patch reference/vita-capture-slots.patch reference/vita-raw-picture-pacing.patch reference/vita-country-setting.patch reference/vita-link-profile.patch reference/vita-board-tick-profile.patch reference/vita-linked-sound.patch reference/vita-sound-wait-sites.patch reference/vita-linked-catchup.patch reference/vita-gxm-stage-timing.patch reference/vita-dirty-tiles.patch reference/vita-race-0096.patch \
    reference/vita-cabinet-exchange.patch reference/linked-pack-drive.patch reference/vita-pcm-scratch.patch reference/vita-fm-clock.patch \
    reference/vita-record-matching.patch reference/race-room-client.patch reference/room-names.patch reference/vita-build-progress.patch "$@"
