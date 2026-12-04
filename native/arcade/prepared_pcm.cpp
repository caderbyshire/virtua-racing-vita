#include "src/machine/multipcm.h"
#include <SDL3/SDL_stdinc.h>
#include <cstdio>
#include <cstring>

bool gew_pcm_device::load_waveforms(const char *path, const std::vector<uint8_t> &rom)
{
    using File = std::unique_ptr<FILE, decltype(&fclose)>;
    File file(fopen(path,"rb"),fclose);
    uint32_t header[4];
    if (!file || rom.size()<512*12 || fread(header,sizeof(header),1,file.get())!=1 ||
        memcmp(header,"VRP1",4) || header[1]!=SDL_crc32(0,rom.data(),rom.size()) ||
        !header[2] || header[2]>16*1024*1024) return false;
    if (fread(m_wave_offsets,sizeof(m_wave_offsets),1,file.get())!=1) return false;
    for (unsigned i=0;i<512;i++) {
        const uint8_t *cue=rom.data()+12*i;
        const unsigned length=65536-((cue[5]<<8)|cue[6]);
        for (uint32_t offset:m_wave_offsets[i])
            if (offset>header[2] || length>header[2]-offset) return false;
    }
    std::vector<int16_t> waves;
    try { waves.resize(header[2]); }
    catch (const std::bad_alloc &) { return false; }
    if (fread(waves.data(),sizeof(int16_t),waves.size(),file.get())!=waves.size()) return false;
    const uint32_t index_crc=SDL_crc32(0,m_wave_offsets,sizeof(m_wave_offsets));
    if (SDL_crc32(index_crc,waves.data(),waves.size()*sizeof(int16_t))!=header[3]) return false;
    m_wave_pool=std::move(waves);
    fprintf(stderr,"VR prepared audio: %s, %u waveform samples\n",path,header[2]);
    return true;
}
