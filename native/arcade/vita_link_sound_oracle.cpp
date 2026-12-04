// Run only in the separate Vita3K correctness build. Replay the actual LAN
// race's UART traffic on a fresh, direct sound board after the cabinets finish.
#include "vita_link_sound.h"
#include "src/machine/model1.h"
#include <algorithm>
#include <vector>
#include <psp2/kernel/clib.h>

namespace {
constexpr size_t target_frames=266184;
struct Read { size_t line; int rx; };
std::vector<int16_t> commands, pcm;
std::vector<Read> reads;
size_t first_line{};
#ifdef VR_LINK_SOUND_CONTINUATION
unsigned continued_ticks{};
#endif
bool active{}, capturing{};
}
void vr_sound_tape_start(model1 &machine)
{
    machine.enable_sound();
    machine.m_audio_out.clear();
    commands.clear(); pcm.clear(); reads.clear();
#ifdef VR_LINK_SOUND_CONTINUATION
    continued_ticks=0;
#endif
    first_line=0; active=true; capturing=false;
}
void vr_sound_tape_read(int rx)
{
    if (active) reads.push_back({commands.size(),rx});
}
void vr_sound_tape_line(int command)
{
    if (active) commands.push_back(int16_t(command));
}
void vr_sound_tape_pcm(model1 &machine,unsigned phase)
{
    if (!active) return;
#ifndef VR_LINK_SOUND_CONTINUATION
    machine.finish_vita_sound();
#endif
    if (phase!=0x14 && !capturing) return;
    if (!capturing) {
        first_line=commands.size()-model1::FRAME_LINES;
        capturing=true;
    }
#ifdef VR_LINK_SOUND_CONTINUATION
    if (machine.sound_work().continued) ++continued_ticks;
}
// Observe the same PCM handed to SDL, retaining packet boundaries chosen by the game.
void vr_sound_tape_submit(model1 &machine)
{
    if (!active || !capturing) return;
#endif
    const auto &samples=machine.m_audio_out;
    const size_t take=std::min(samples.size(),2*target_frames-pcm.size());
    pcm.insert(pcm.end(),samples.begin(),samples.begin()+take);
    if (pcm.size()==2*target_frames) active=false;
}
bool vr_sound_tape_check(model1 &machine)
{
    active=false;
    if (!capturing || pcm.size()!=2*target_frames) return false;
#ifdef VR_LINK_SOUND_CONTINUATION
    sceClibPrintf("VR linked sound oracle: %u active driving ticks continued\n",continued_ticks);
    if (!continued_ticks) return false;
#endif
    machine.enable_sound();
    auto *board=machine.audio();
    std::vector<int16_t> line_pcm;
    size_t read=0,samples=0;
    int rx=-1,delay=0;
    for (size_t i=0;i<commands.size();++i) {
        while (read<reads.size() && reads[read].line==i) {
            if (rx!=reads[read++].rx) {
                sceClibPrintf("VR linked sound UART mismatch at line %u\n",unsigned(i)); return false;
            }
            rx=-1;
        }
        if (commands[i]>=0) board->rx_byte(uint8_t(commands[i]));
        if (delay>0) delay-=656;
        if (rx<0 && delay<=0 && board->tx_pending()) { rx=board->tx_byte(); delay=5120; }
        line_pcm.clear();
        board->run(41.0,line_pcm);
        if (i<first_line) continue;
        const size_t take=std::min(line_pcm.size(),pcm.size()-samples);
        if (!std::equal(line_pcm.begin(),line_pcm.begin()+take,pcm.begin()+samples)) {
            sceClibPrintf("VR linked sound PCM mismatch at stereo frame %u\n",unsigned(samples/2)); return false;
        }
        samples+=take;
    }
    if (samples!=pcm.size() || read!=reads.size() ||
        std::none_of(pcm.begin(),pcm.end(),[](int16_t s){return s!=0;})) return false;
    sceClibPrintf("VR linked sound oracle: %u stereo frames bit-exact, %u UART reads, %u scanlines\n",
                  unsigned(samples/2),unsigned(read),unsigned(commands.size()));
    return true;
}
