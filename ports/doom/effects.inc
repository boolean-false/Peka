/* Звук DMX из IWAD. Один раз передаём 8-битные отсчёты каждого эффекта */
#include "w_wad.h"
#include "z_zone.h"

static byte uploaded[NUMSFX];
static int caps;

/* При совпадении индексов двух голосов просто отправим параметры ещё раз */
typedef struct { int handle, level, pan; } VoiceState;
static VoiceState recent[32];

void I_SetChannels(void) {
    caps = d2_sys(D2_AUDIO_CAPS, 0);
    if (caps < 0) caps = 0;
}

int I_GetSfxLumpNum(sfxinfo_t *info) {
    char name[9];
    if (info->link) info = info->link;
    snprintf(name, sizeof(name), "ds%.6s", info->name);
    return W_CheckNumForName(name);
}

static unsigned get16(const byte *p) {
    return p[0] | p[1] << 8;
}

static int upload(int id) {
    int lump = S_sfx[id].lumpnum;
    if (lump < 0) return 0;
    int size = W_LumpLength(lump);
    if (size < 9 || size > 65544) return 0;
    const byte *data = W_CacheLumpNum(lump, PU_CACHE);
    unsigned count = get16(data+4) | get16(data+6) << 16;
    if (get16(data) != 3 || !count || count > (unsigned)size - 8) return 0;
    unsigned desc[4] = {id, get16(data+2), count, (unsigned)(data+8)};
    return d2_sys(D2_SOUND_LOAD, (int)desc) == 0;
}

static int params(int volume, int pitch) {
    if (volume < 0) volume = 0;
    if (volume > 15) volume = 15;
    return (volume * 17 << 16) | ((unsigned)(pitch & 255) << 24);
}

int I_StartSound(int id, int volume, int sep, int pitch, int priority) {
    (void)priority;
    if (id <= 0 || id >= NUMSFX || !(caps & D2_AUDIO_PCM)) return -1;
    if (!uploaded[id]) uploaded[id] = upload(id);
    if (!uploaded[id]) return -1;
    int level = params(volume, pitch);
    int handle = d2_sys(D2_SOUND_PLAY, id | level);
    if (handle <= 0) return -1;
    recent[handle & 31] = (VoiceState){handle, level, sep};
    if (sep != 128 && (caps & D2_AUDIO_PAN)) d2_sound_pan(handle, sep);
    return handle;
}

int I_SoundIsPlaying(int handle) {
    return handle > 0 && d2_sys(D2_SOUND_ACTIVE, handle) == 1;
}

void I_UpdateSoundParams(int handle, int volume, int sep, int pitch) {
    if (handle <= 0) return;
    VoiceState *prev = &recent[handle & 31];
    int level = params(volume, pitch);
    if (prev->handle != handle || prev->level != level)
        d2_sys(D2_SOUND_UPDATE, handle | level);
    if ((caps & D2_AUDIO_PAN) && (prev->handle != handle || prev->pan != sep))
        d2_sound_pan(handle, sep);
    *prev = (VoiceState){handle, level, sep};
}

void I_StopSound(int handle) {
    if (handle > 0) d2_sys(D2_SOUND_STOP, handle);
}
