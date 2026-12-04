#include "controls.h"

static int pedal(int raw, int maximum)
{
    const int minimum = 0x38;
    if (raw <= minimum) return 0;
    if (raw >= maximum) return 255;
    return (raw - minimum) * 255 / (maximum - minimum);
}

/* Arcade V60 routine 0xfe6776. The edge indicators are signed bytes
   expanded to a word: a pedal crossing its midpoint produces -1. */
void vr_read_controls(VRControls *s, uint8_t wheel, uint8_t accelerator, uint8_t brake)
{
    s->previous_wheel = s->wheel;
    s->previous_accelerator = s->accelerator;
    s->previous_brake = s->brake;

    const int delta = (int)wheel - 128;
    int magnitude = (delta < 0 ? -delta : delta) - 5;
    if (magnitude < 0) magnitude = 0;
    if (magnitude > 75) magnitude = 75;
    s->wheel = (delta < 0 ? -magnitude : magnitude) * 255 / 150;
    s->accelerator = pedal(accelerator, 0xc0);
    s->brake = pedal(brake, 0xa0);
    s->accelerator_pressed = (s->accelerator & ~s->previous_accelerator & 128) ? -1 : 0;
    s->brake_pressed = (s->brake & ~s->previous_brake & 128) ? -1 : 0;
}
