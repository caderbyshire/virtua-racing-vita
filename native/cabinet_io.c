#include "cabinet_io.h"

/* The car asks for a scan through mailbox 0x20. Inputs latch one at a time,
 * including the gap when the cabinet switches to the second connector.
 * Times are offsets on the original input board's 4 MHz clock. */
static const uint16_t latch_at[] = {
    3727, 5105, 6483, 7861, 10918, 12296, 13674, 15052,
    18095, 19007, 19919, 22510, 23422, 24334, 25246
};

enum phase {
    POWER, SIGNATURE, RESET_PORT, PUBLISH_SETTINGS, STATUS, COMMAND,
    LATCH, PUBLISH_INPUT, LAMP, PUBLISH_LAMP, DRIVE_MODE, DRIVE_INPUT,
    ACKNOWLEDGE, READ_SETTINGS, SAVE_WORD
};

void vr_cabinet_io_reset(VRCabinetIO *io)
{
    *io = (VRCabinetIO){.phase=POWER, .next=172096, .save_word=64};
}

static void after(VRCabinetIO *io, enum phase phase, unsigned clocks)
{
    io->phase = phase;
    io->next += clocks;
}

static uint16_t setting(const VRCabinetIO *io)
{
    unsigned byte = 2u * io->save_word;
    return (uint16_t)((io->settings[byte] << 8) | io->settings[byte + 1]);
}

void vr_cabinet_io_run(VRCabinetIO *io, double clocks, uint8_t shared[2048],
                       const uint8_t buttons[3], const uint8_t analog[8],
                       uint16_t settings[64], uint8_t *lamps)
{
    io->clocks += clocks;
    while (io->next < io->clocks) {
        switch (io->phase) {
        case POWER:
            *lamps = 0;
            for (unsigned n=0; n<64; ++n) {
                io->settings[2*n] = (uint8_t)(settings[n] >> 8);
                io->settings[2*n+1] = (uint8_t)settings[n];
            }
            after(io, SIGNATURE, 183490);
            break;
        case SIGNATURE:
            if (shared[0x1a+io->index] != (uint8_t)"SEGA"[io->index]) {
                io->index = 0;
                after(io, SIGNATURE, 1112);
            } else if (++io->index < 4) after(io, SIGNATURE, 1107);
            else after(io, RESET_PORT, 797);
            break;
        case RESET_PORT:
            shared[0x10] = 0;
            io->index = 0;
            after(io, PUBLISH_SETTINGS, 946);
            break;
        case PUBLISH_SETTINGS:
            shared[0x100 + io->index] = io->settings[io->index];
            if (++io->index < 128) after(io, PUBLISH_SETTINGS, 949);
            else after(io, STATUS, 1789);
            break;
        case STATUS:
            shared[0x21] = io->save_word;
            after(io, COMMAND, 1213);
            break;
        case COMMAND:
            switch (shared[0x20]) {
            case 1:
                io->index = 0;
                after(io, LATCH, latch_at[0]-1970);
                break;
            case 2:
                io->index = 0;
                after(io, READ_SETTINGS, 1130);
                break;
            case 3:
                io->index = 0;
                io->sample = 3;
                after(io, ACKNOWLEDGE, 840);
                break;
            default:
                if (io->save_word < 64) {
                    /* The firmware's serial write takes seven extra clocks per set bit. */
                    after(io, SAVE_WORD, 2515 + 7u*(unsigned)__builtin_popcount(setting(io)));
                } else after(io, STATUS, 887);
                break;
            }
            break;
        case LATCH:
            if (io->index < 8) io->sample = analog[io->index];
            else if (io->index < 11) io->sample = buttons[io->index-8];
            else io->sample = 0xff;
            after(io, PUBLISH_INPUT, io->index < 8 ? 1211 : 759);
            break;
        case PUBLISH_INPUT: {
            unsigned n = io->index++;
            shared[n] = io->sample;
            if (n < 14) after(io, LATCH, latch_at[n+1]-latch_at[n]-(n<8 ? 1211 : 759));
            else after(io, LAMP, io->lamp_warmup < 255 ? 198 : 1247);
            break;
        }
        case LAMP:
            if (io->lamp_warmup < 255) {
                ++io->lamp_warmup;
                *lamps = 0;
                after(io, DRIVE_MODE, 2259);
            } else {
                io->sample = shared[0x0f];
                after(io, PUBLISH_LAMP, 29);
            }
            break;
        case PUBLISH_LAMP:
            *lamps = io->sample;
            after(io, DRIVE_MODE, 2249);
            break;
        case DRIVE_MODE:
            io->sample = 0;
            if (shared[0x12]&1) after(io, DRIVE_INPUT, 822);
            else after(io, ACKNOWLEDGE, 1933);
            break;
        case DRIVE_INPUT:
            shared[0x11] = 0xff;
            after(io, ACKNOWLEDGE, 922);
            break;
        case READ_SETTINGS:
            io->settings[io->index] = shared[0x100 + io->index];
            if (++io->index < 128) after(io, READ_SETTINGS, 1145);
            else {
                io->save_word = io->sample = 0;
                after(io, ACKNOWLEDGE, 861);
            }
            break;
        case SAVE_WORD:
            settings[io->save_word] = setting(io);
            ++io->save_word;
            after(io, STATUS, 7961);
            break;
        case ACKNOWLEDGE:
            shared[0x20] = 0;
            if (io->sample == 3) after(io, PUBLISH_SETTINGS, 938);
            else after(io, STATUS, 922);
            break;
        }
    }
}
