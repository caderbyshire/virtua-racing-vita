cmake_minimum_required(VERSION 3.16)
project(vr_arcade_vita LANGUAGES C CXX ASM)
set(CMAKE_CXX_STANDARD 20)
set(ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../reference/model1-recomps")
include("${VITASDK}/share/vita.cmake")
find_package(SDL3 CONFIG REQUIRED)
file(GLOB GAME CONFIGURE_DEPENDS "${ROOT}/src/games/vr/*.cpp")

file(GLOB COMPILED CONFIGURE_DEPENDS "${CMAKE_BINARY_DIR}/generated/*.cpp")
if(NOT COMPILED)
    message(FATAL_ERROR "Generate the ROM translation with tools/build-arcade-vita.sh")
endif()
set(BOARD src/core/v60_device.cpp src/core/mb86233.cpp src/rt/rec_rt.cpp src/games/game.cpp
    src/machine/model1.cpp src/machine/model1_tgp.cpp src/machine/model1_tgp_lle.cpp
    src/machine/model1_sky.cpp src/machine/model1_interp.cpp
    src/machine/model1_gpu.cpp src/machine/model1_edge_aa.cpp src/machine/model1io.cpp
    src/machine/model1io2.cpp src/machine/m1audio.cpp src/machine/multipcm.cpp src/machine/dsbz80.cpp
    src/machine/mpeg_audio.cpp third_party/ymfm/ymfm_opn.cpp third_party/ymfm/ymfm_adpcm.cpp
    third_party/ymfm/ymfm_ssg.cpp third_party/z80/z80.c third_party/musashi/m68kcpu.c
    third_party/musashi/softfloat/softfloat.c)
list(TRANSFORM BOARD PREPEND "${ROOT}/")
# The handheld's pinned workers and three scanline bands are specific to the Vita renderer.
set(VITA_VIDEO "${CMAKE_CURRENT_BINARY_DIR}/vita_grid_video.cpp")
add_custom_command(OUTPUT "${VITA_VIDEO}"
    COMMAND patch --batch --fuzz=0 -o "${VITA_VIDEO}" "${ROOT}/src/machine/model1_video.cpp"
            -i "${CMAKE_CURRENT_SOURCE_DIR}/vita_grid_renderer.patch"
    DEPENDS "${ROOT}/src/machine/model1_video.cpp" "${CMAKE_CURRENT_SOURCE_DIR}/vita_grid_renderer.patch"
    VERBATIM)
list(APPEND BOARD "${VITA_VIDEO}")
set_property(SOURCE ${ROOT}/src/core/mb86233.cpp ${ROOT}/src/machine/model1_tgp_lle.cpp
    APPEND PROPERTY COMPILE_DEFINITIONS VR_COMPILED_TGP)
set_property(SOURCE ${ROOT}/src/machine/model1_tgp_lle.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_NATIVE_RACING_GEOMETRY)
set_property(SOURCE ../racing_geometry.cpp APPEND PROPERTY COMPILE_OPTIONS -ffp-contract=off)
set_property(SOURCE ${ROOT}/src/core/mb86233.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/generated")
set_property(SOURCE ${ROOT}/src/machine/model1.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_VITA_RAM_WORDS)
set_property(SOURCE ${ROOT}/src/machine/model1_interp.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_VITA_MATRIX_WRITERS)
set(MESH_INDEX "${CMAKE_BINARY_DIR}/generated/vr-mesh.inc")
add_custom_command(OUTPUT "${MESH_INDEX}"
    COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/prepare-vita-meshes.py"
        "${ROOT}/build/vr/polygons.bin" "${MESH_INDEX}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/prepare-vita-meshes.py" "${ROOT}/build/vr/polygons.bin" VERBATIM)
set(MODEL_INDEX "${CMAKE_BINARY_DIR}/generated/vr-models.inc")
set(MODEL_POSITIONS "${CMAKE_BINARY_DIR}/generated/vr-model-positions.bin")
add_custom_command(OUTPUT "${MODEL_INDEX}" "${MODEL_POSITIONS}"
    COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/prepare-vita-models.py"
        "${ROOT}/build/vr/polygons.bin" "${MODEL_INDEX}" "${MODEL_POSITIONS}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/prepare-vita-models.py" "${ROOT}/build/vr/polygons.bin" VERBATIM)
set_property(SOURCE ${VITA_VIDEO} APPEND PROPERTY OBJECT_DEPENDS "${MESH_INDEX};${MODEL_INDEX}")
set_property(SOURCE ${VITA_VIDEO} APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/generated" "${ROOT}/src/machine")
set_property(SOURCE ${VITA_VIDEO} APPEND PROPERTY COMPILE_DEFINITIONS VR_NATIVE_MESH)
set(IO_PROGRAM "${CMAKE_BINARY_DIR}/generated/vr-io.inc")
add_custom_command(OUTPUT "${IO_PROGRAM}"
    COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/translate-vr-io.py"
        "${ROOT}/build/vr/ioboard.bin" "${ROOT}/third_party/z80/z80.c" "${IO_PROGRAM}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/translate-vr-io.py" "${ROOT}/build/vr/ioboard.bin"
        "${ROOT}/third_party/z80/z80.c" VERBATIM)
set_property(SOURCE ${ROOT}/third_party/z80/z80.c APPEND PROPERTY OBJECT_DEPENDS "${IO_PROGRAM}")
set_property(SOURCE ${ROOT}/third_party/z80/z80.c APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/generated")
set_property(SOURCE ${ROOT}/third_party/z80/z80.c ${ROOT}/src/machine/model1io.cpp
    APPEND PROPERTY COMPILE_DEFINITIONS VR_NATIVE_IO)
set_property(SOURCE ${ROOT}/src/machine/model1io.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_STATIC_CABINET_ONLY)
set_property(SOURCE ${ROOT}/src/core/mb86233.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_STATIC_GEOMETRY_ONLY)
set_property(SOURCE ${ROOT}/third_party/musashi/m68kcpu.c APPEND PROPERTY COMPILE_DEFINITIONS VR_STATIC_SOUND_ONLY)
set(PROGRAM_ID "${CMAKE_BINARY_DIR}/generated/vr-program-identity.inc")
set(REGION_DIR "${ROOT}/build/vr")
add_custom_command(OUTPUT "${PROGRAM_ID}"
    COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/vita_program_identity.py" "${REGION_DIR}" "${PROGRAM_ID}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/vita_program_identity.py" "${REGION_DIR}/maincpu.bin"
        "${REGION_DIR}/tgp_program.bin" "${REGION_DIR}/ioboard.bin" "${REGION_DIR}/sndcpu.bin" VERBATIM)
set_property(SOURCE main.cpp APPEND PROPERTY OBJECT_DEPENDS "${PROGRAM_ID}")
set_property(SOURCE main.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/generated")
set(SOUND_PROGRAM "${CMAKE_BINARY_DIR}/generated/vr-sound.inc")
add_custom_command(OUTPUT "${SOUND_PROGRAM}"
    COMMAND python3 "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/translate-vr-sound.py"
        "${ROOT}/build/vr/sndcpu.bin" "${ROOT}/build/musashi/m68kops.c" "${SOUND_PROGRAM}"
    DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/../../tools/translate-vr-sound.py"
        "${ROOT}/build/vr/sndcpu.bin" "${ROOT}/build/musashi/m68kops.c" VERBATIM)
set_property(SOURCE ${ROOT}/third_party/musashi/m68kcpu.c APPEND PROPERTY OBJECT_DEPENDS "${SOUND_PROGRAM}")
set_property(SOURCE ${ROOT}/third_party/musashi/m68kcpu.c APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/generated")
set_property(SOURCE ${ROOT}/third_party/musashi/m68kcpu.c ${ROOT}/src/machine/m1audio.cpp
    APPEND PROPERTY COMPILE_DEFINITIONS VR_NATIVE_SOUND)
add_executable(vr-arcade main.cpp linked_play.cpp vita_room_menu.cpp vita_menu.cpp prepared_pcm.cpp ../cabinet_io.c ../racing_geometry.cpp
    ${ROOT}/third_party/arcade-lan/src/lan.c ${ROOT}/third_party/arcade-lan/src/lan_udp.c ../screen.c coro_armv7.S coro_armv7.cpp ${BOARD} ${GAME} ${COMPILED})
target_sources(vr-arcade PRIVATE ../controls.c vita_tls.c model_positions.S)
set_property(SOURCE model_positions.S APPEND PROPERTY OBJECT_DEPENDS "${MODEL_POSITIONS}")
set_property(SOURCE model_positions.S APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_BINARY_DIR}/generated")
target_include_directories(vr-arcade PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/.." ${ROOT}/third_party/arcade-lan/include ${ROOT}/build/obj ${ROOT} ${ROOT}/src/core/shim_include ${ROOT}/third_party/glm
    ${ROOT}/src/rt ${ROOT}/build/musashi ${ROOT}/third_party/musashi)
target_compile_options(vr-arcade PRIVATE -O2 -ffunction-sections -fdata-sections)
target_link_options(vr-arcade PRIVATE -Wl,--gc-sections -Wl,-u,sceUserMainThreadStackSize "-Wl,-T,${CMAKE_CURRENT_SOURCE_DIR}/vita-segments.ld")
set_property(TARGET vr-arcade APPEND PROPERTY LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/vita-segments.ld")
# Native SDL workers need distinct GCC thread-local objects.
target_link_options(vr-arcade PRIVATE "LINKER:--wrap=__emutls_get_address")
target_link_libraries(vr-arcade PRIVATE SDL3::SDL3 SceDisplay_stub SceCtrl_stub SceSysmem_stub SceNet_stub SceSysmodule_stub ScePower_stub pthread m)
vita_create_self(vr-arcade.self vr-arcade)
set(MENU_ASSETS "${CMAKE_CURRENT_BINARY_DIR}/menu")
set(BAKE "${CMAKE_CURRENT_SOURCE_DIR}/../../tools")
if(DEFINED ENV{VR_PREPARED_MENU})
    file(MAKE_DIRECTORY "${MENU_ASSETS}")
    foreach(asset body.fnt title.fnt backdrop.bmp bg.png startup.png)
        configure_file("$ENV{VR_PREPARED_MENU}/${asset}" "${MENU_ASSETS}/${asset}" COPYONLY)
    endforeach()
else()
    add_custom_command(OUTPUT "${MENU_ASSETS}/body.fnt" "${MENU_ASSETS}/title.fnt" "${MENU_ASSETS}/backdrop.bmp"
        COMMAND sh "${BAKE}/bake-vita-menu.sh" "${MENU_ASSETS}" "${ROOT}/assets"
        DEPENDS "${BAKE}/bake-vita-menu.sh" "${BAKE}/bake-menu-font.c"
            "${ROOT}/assets/fonts/BarlowCondensed-SemiBold.ttf" "${ROOT}/assets/fonts/BarlowCondensed-BoldItalic.ttf"
            "${ROOT}/assets/games/vr/screenshots/bay-bridge.png" VERBATIM)
endif()
set(AUDIO_ASSETS "${CMAKE_CURRENT_BINARY_DIR}/audio")
foreach(chip pcm1 pcm2)
    add_custom_command(OUTPUT "${AUDIO_ASSETS}/${chip}.vra"
        COMMAND python3 "${BAKE}/prepare-vita-audio.py" "${ROOT}/build/vr/${chip}.bin" "${AUDIO_ASSETS}/${chip}.vra"
        DEPENDS "${BAKE}/prepare-vita-audio.py" "${ROOT}/build/vr/${chip}.bin" VERBATIM)
endforeach()
option(VR_VITA_GXM "Build the native GXM polygon renderer" ON)
option(VR_VITA_GXM_PRESENT "Compose and present race pictures on GXM" ON)
option(VR_LAN_FRAME_PROFILE "Measure 300 solo and linked pictures on Vita" OFF)
option(VR_BOARD_TICK_PROFILE "Compare solo and linked board ticks on Vita" OFF)
option(VR_ENHANCED_GXM "Build the experimental three-mode GXM bubble" OFF)
option(VR_VITA_0096 "Package the three-mode 00.96 performance candidate alongside 00.95" OFF)
if(VR_VITA_0096)
    set(VR_ENHANCED_GXM ON)
    set(VR_GXM_FUSED_MESH ON)
    set(VR_GXM_VISIBLE_PROJECTION ON)
endif()
option(VR_LINK_SOUND_WAIT_TRACE "Trace linked sound join sites and worker cores" OFF)
option(VR_LINK_SOUND_AB "Compare direct and worker-queued sound in one linked race" OFF)
option(VR_LINK_SOUND_CATCHUP_AB "Compare one-tick and two-tick linked sound batches" OFF)
if(VR_LINK_SOUND_CATCHUP_AB)
    set(VR_LINK_SOUND_AB ON)
endif()
option(VR_LINK_SOUND_ORACLE "Replay the linked UART stream on the reference sound board" OFF)
set(ARCADE_VERSION "00.19")
if(VR_VITA_GXM AND VR_VITA_GXM_PRESENT)
    set(ARCADE_VERSION "00.95")
    if(VR_LINK_SOUND_WAIT_TRACE OR VR_LINK_SOUND_CATCHUP_AB)
        set(ARCADE_VERSION "00.94")
    endif()
    if(VR_LAN_FRAME_PROFILE OR VR_BOARD_TICK_PROFILE OR (VR_LINK_SOUND_AB AND NOT VR_LINK_SOUND_CATCHUP_AB))
        set(ARCADE_VERSION "00.93")
    endif()
    set_property(SOURCE main.cpp vita_gpu.cpp ${ROOT}/src/machine/model1_gpu.cpp ${ROOT}/src/machine/model1.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS VR_VITA_GXM_PRESENT)
endif()
if(VR_VITA_GXM)
    target_sources(vr-arcade PRIVATE vita_gpu.cpp shaders/programs.S)
    set_property(SOURCE shaders/programs.S APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
    set_property(SOURCE shaders/programs.S APPEND PROPERTY OBJECT_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/shaders/texture_v.gxp;${CMAKE_CURRENT_SOURCE_DIR}/shaders/texture_f.gxp")
    set_property(SOURCE main.cpp vita_menu.cpp ${VITA_VIDEO} APPEND PROPERTY COMPILE_DEFINITIONS VR_VITA_GXM)
    target_link_libraries(vr-arcade PRIVATE SceGxm_stub SceKernelDmacMgr_stub)
    set(GXM_LICENSE FILE "${CMAKE_CURRENT_SOURCE_DIR}/shaders/LICENSE" licenses/libvita2d.txt)
endif()
if(VR_VITA_0096)
    set(ARCADE_VERSION "00.96")
    set_property(SOURCE main.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_ENHANCED_RUN_ID="0096")
endif()
set_property(SOURCE main.cpp APPEND PROPERTY COMPILE_DEFINITIONS ARCADE_VERSION="${ARCADE_VERSION}")
set(ART "${CMAKE_CURRENT_SOURCE_DIR}/art")
if(NOT DEFINED ENV{VR_PREPARED_MENU})
    add_custom_command(OUTPUT "${MENU_ASSETS}/bg.png" "${MENU_ASSETS}/startup.png"
        COMMAND ${CMAKE_COMMAND} -E make_directory "${MENU_ASSETS}"
        COMMAND sh "${BAKE}/release-magick.sh" "${ART}/pic0.png" -resize 840x500^ -gravity center -extent 840x500 -strip "PNG8:${MENU_ASSETS}/bg.png"
        COMMAND sh "${BAKE}/release-magick.sh" "${ART}/pic0.png" -crop 485x274+475+255 +repage -resize 280x158! -strip "PNG8:${MENU_ASSETS}/startup.png"
        DEPENDS "${ART}/pic0.png" VERBATIM)
endif()
if(VR_LINK_SOUND_ORACLE AND (VR_BOARD_TICK_PROFILE OR VR_LAN_FRAME_PROFILE OR VR_LINK_SOUND_WAIT_TRACE))
    message(FATAL_ERROR "Select the linked sound schedule to verify.")
endif()
if(VR_LINK_SOUND_WAIT_TRACE AND (VR_BOARD_TICK_PROFILE OR VR_LAN_FRAME_PROFILE OR VR_LINK_SOUND_AB))
    message(FATAL_ERROR "Select a single timing diagnostic per VPK.")
endif()
if((VR_BOARD_TICK_PROFILE AND VR_LAN_FRAME_PROFILE) OR (VR_LINK_SOUND_AB AND (VR_BOARD_TICK_PROFILE OR VR_LAN_FRAME_PROFILE)))
    message(FATAL_ERROR "Select a single timing diagnostic per VPK.")
endif()
set(VR_TITLE VRAC00006)
set(VR_NAME "Virtua Racing Arcade")
if(VR_LAN_FRAME_PROFILE)
    set(VR_TITLE VRAC00913)
    set(VR_NAME "VR Link Timing")
    target_sources(vr-arcade PRIVATE vita_link_profile.cpp)
    target_link_options(vr-arcade PRIVATE "-Wl,--wrap=lan_udp_receive,--wrap=lan_udp_send")
    set_property(SOURCE main.cpp linked_play.cpp ../screen.c ${VITA_VIDEO}
        APPEND PROPERTY COMPILE_DEFINITIONS VR_LAN_FRAME_PROFILE)
elseif(VR_BOARD_TICK_PROFILE)
    set(VR_TITLE VRAC00914)
    set(VR_NAME "VR Board Timing")
    target_sources(vr-arcade PRIVATE vita_tick_profile.cpp)
    set_property(SOURCE main.cpp linked_play.cpp ${ROOT}/src/machine/model1.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS VR_BOARD_TICK_PROFILE)
elseif(VR_LINK_SOUND_AB)
    set(VR_TITLE VRAC00915)
    set(VR_NAME "VR Linked Sound")
    if(VR_LINK_SOUND_CATCHUP_AB)
        set(VR_TITLE VRAC00917)
        set(VR_NAME "VR Sound Catch-up")
        set_property(SOURCE main.cpp linked_play.cpp vita_link_sound.cpp vita_link_sound_oracle.cpp
            APPEND PROPERTY COMPILE_DEFINITIONS VR_LINK_SOUND_CATCHUP_AB)
    endif()
    target_sources(vr-arcade PRIVATE vita_link_sound.cpp)
    set_property(SOURCE main.cpp linked_play.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_LINK_SOUND_AB)
    set_property(SOURCE ../screen.c APPEND PROPERTY COMPILE_DEFINITIONS VR_LAN_FRAME_PROFILE VR_LINK_SOUND_AB)
elseif(VR_LINK_SOUND_WAIT_TRACE)
    set(VR_TITLE VRAC00916)
    set(VR_NAME "VR Sound Wait")
    target_sources(vr-arcade PRIVATE vita_sound_wait_trace.cpp)
    target_compile_definitions(vr-arcade PRIVATE VR_LINK_SOUND_WAIT_TRACE)
else()
    set_property(SOURCE main.cpp linked_play.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_LINK_DRIVE_REPORT)
endif()
if(VR_LINK_SOUND_CATCHUP_AB OR NOT (VR_LINK_SOUND_AB OR VR_LINK_SOUND_WAIT_TRACE OR VR_LAN_FRAME_PROFILE OR VR_BOARD_TICK_PROFILE))
    set_property(SOURCE main.cpp linked_play.cpp vita_link_sound_oracle.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS VR_LINK_SOUND_CONTINUATION)
endif()
if(VR_LINK_SOUND_ORACLE)
    target_sources(vr-arcade PRIVATE vita_link_sound_oracle.cpp)
    set_property(SOURCE main.cpp linked_play.cpp ${ROOT}/src/machine/model1.cpp vita_link_sound_oracle.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS VR_LINK_SOUND_ORACLE)
endif()
option(VR_GXM_VISIBLE_PROJECTION "Project shared grid vertices on first use by a visible face" OFF)
if(VR_GXM_VISIBLE_PROJECTION)
    set_property(SOURCE ${VITA_VIDEO} APPEND PROPERTY COMPILE_DEFINITIONS VR_GXM_VISIBLE_PROJECTION)
endif()
option(VR_GXM_FUSED_MESH "Experimentally pack Enhanced vertices from cabinet-ordered faces" OFF)
if(VR_GXM_FUSED_MESH)
    if(NOT VR_ENHANCED_GXM)
        message(FATAL_ERROR "Fused mesh packing requires Enhanced GXM")
    endif()
    set_property(SOURCE ${VITA_VIDEO} vita_gpu.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_GXM_FUSED_MESH)
endif()
option(VR_GXM_STAGE_TRACE "Build the one-pass Enhanced CPU stage diagnostic" OFF)
if(VR_GXM_STAGE_TRACE AND NOT VR_ENHANCED_GXM)
    message(FATAL_ERROR "Stage timing requires Enhanced GXM")
endif()
if(VR_ENHANCED_GXM)
    if(NOT VR_VITA_GXM_PRESENT OR NOT VR_VITA_GXM OR NOT VR_TITLE STREQUAL VRAC00006)
        message(FATAL_ERROR "Enhanced GXM requires the normal playable GXM configuration")
    endif()
    set(VR_TITLE VRGX00095)
    set(VR_NAME "VR Enhanced GXM")
    set(VR_BENCH_TITLE VRGB00095)
    if(VR_VITA_0096)
        set(VR_TITLE VRGX00096)
        set(VR_NAME "VR Enhanced 00.96")
        set(VR_BENCH_TITLE VRGB00096)
    endif()
    set(VR_INPUT_REPLAY FILE "${CMAKE_CURRENT_SOURCE_DIR}/big-forest-finish.m1input" big-forest-finish.m1input)
    set_property(SOURCE ../screen.c APPEND PROPERTY COMPILE_DEFINITIONS VR_ENHANCED_GXM)
    set_property(SOURCE main.cpp vita_menu.cpp vita_gpu.cpp ${VITA_VIDEO}
        APPEND PROPERTY COMPILE_DEFINITIONS VR_ENHANCED_GXM)
    target_link_libraries(vr-arcade PRIVATE SceAppMgr_stub)
endif()
set(VR_VPK_CONTENT
    FILE "${ART}/icon0.png" sce_sys/icon0.png "${ART}/pic0.png" sce_sys/pic0.png
         "${ART}/template.xml" sce_sys/livearea/contents/template.xml
         "${MENU_ASSETS}/bg.png" sce_sys/livearea/contents/bg.png "${MENU_ASSETS}/startup.png" sce_sys/livearea/contents/startup.png
    ${VR_INPUT_REPLAY} ${GXM_LICENSE} FILE "${AUDIO_ASSETS}/pcm1.vra" audio/pcm1.vra "${AUDIO_ASSETS}/pcm2.vra" audio/pcm2.vra
         "${MENU_ASSETS}/body.fnt" menu/body.fnt "${MENU_ASSETS}/title.fnt" menu/title.fnt
         "${MENU_ASSETS}/backdrop.bmp" menu/backdrop.bmp "${ROOT}/assets/fonts/OFL.txt" menu/OFL.txt)
if(VR_PLAYABLE_ONLY)
    set_property(SOURCE main.cpp APPEND PROPERTY COMPILE_DEFINITIONS VR_BUNDLED_ARCADE)
    foreach(region maincpu copro_tables polygons sndcpu pcm1 pcm2 copro_data tgp_program ioboard)
        list(APPEND VR_VPK_CONTENT FILE "${REGION_DIR}/${region}.bin" "arcade/${region}.bin")
    endforeach()
    list(APPEND VR_VPK_CONTENT FILE "${CMAKE_CURRENT_BINARY_DIR}/93c45.bin" arcade/93c45.bin)
endif()
# The VitaSDK macro appends flags in its caller's scope.
function(vr_package target id name)
    vita_create_vpk(${target} ${id} vr-arcade.self VERSION ${ARCADE_VERSION} NAME "${name}" ${VR_VPK_CONTENT} ${ARGN})
endfunction()
vr_package(vr-arcade.vpk ${VR_TITLE} "${VR_NAME}")
if(VR_GXM_STAGE_TRACE)
    set_property(SOURCE main.cpp vita_gpu.cpp ${ROOT}/src/machine/model1_gpu.cpp ${ROOT}/src/machine/model1.cpp
        APPEND PROPERTY COMPILE_DEFINITIONS VR_GXM_STAGE_TRACE)
    vr_package(vr-gxm-stages.vpk VRGT00095 "VR GXM Stage Timing")
elseif(VR_ENHANCED_GXM)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/enhanced-pair.txt" CONTENT "Big Forest full-race pair\n")
    vr_package(vr-enhanced-ab.vpk ${VR_BENCH_TITLE} "VR GXM Benchmark"
        FILE "${CMAKE_CURRENT_BINARY_DIR}/enhanced-pair.txt" enhanced-pair.txt)
endif()
