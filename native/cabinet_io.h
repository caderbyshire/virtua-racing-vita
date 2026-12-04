#ifndef VR_CABINET_IO_H
#define VR_CABINET_IO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

/* State of the Virtua Racing input and settings service. It can be copied to
 * pause a cabinet or restore a linked race between any two input samples. */
typedef struct {
    double clocks;
    uint64_t next;
    uint8_t phase, index, save_word, sample, lamp_warmup;
    uint8_t settings[128];
} VRCabinetIO;

void vr_cabinet_io_reset(VRCabinetIO *io);
void vr_cabinet_io_run(VRCabinetIO *io, double clocks, uint8_t shared[2048],
                       const uint8_t buttons[3], const uint8_t analog[8],
                       uint16_t settings[64], uint8_t *lamps);
#ifdef __cplusplus
}
#endif
#endif
