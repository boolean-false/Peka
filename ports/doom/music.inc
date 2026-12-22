/* Разбор MUS остаётся в госте. Карта получает события и двухоператорные тембры */
int I_RegisterSong(void *data) {
    if (!data) return -1;
    for (int i = 1; i < NUMMUSIC; ++i) {
        if (S_music[i].data == data) return S_music[i].lumpnum;
    }
    return -1;
}

void I_SetMusicVolume(int volume) {
    if (volume < 0) volume = 0;
    if (volume > 15) volume = 15;
    d2_sys(D2_TRACK_VOLUME, volume * 17);
}

static int sequence(const byte *p, int size, unsigned *out, unsigned *duration) {
    if (size < 16 || memcmp(p, "MUS\x1a", 4)) return -1;
    unsigned pos = get16(p+6), end = pos + get16(p+4);
    if (pos < 16 + 2*get16(p+12) || end > (unsigned)size) return -1;
    unsigned tick = 0, count = 0;
    byte velocity[16], program[16] = {0};
    memset(velocity, 100, sizeof(velocity));
    static const byte control[] = {0,0,1,7,10,11,91,93,64,67,120,123,126,127,121};
    while (pos < end) {
        int code = p[pos++], ch = code & 15, type = (code >> 4) & 7;
        if (type == 6) {
            *duration = tick;
            return tick ? (int)count : -1;
        }
        if (pos == end || count >= 32768) return -1;
        unsigned a = p[pos++], b = 0, op = 0, patch = 0;
        if (type == 0) op = 0x80;
        else if (type == 1) {
            if (a & 128) {
                if (pos == end) return -1;
                velocity[ch] = p[pos++];
                a &= 127;
            }
            op = 0x90;
            b = velocity[ch];
            if (ch == 15 && (a < 35 || a > 81)) op = 0;
            patch = ch == 15 ? a + 93 : program[ch];
        } else if (type == 2) {
            op = 0xe0;
            b = a >> 1;
            a = (a & 1) << 6;
        } else if (type == 3) {
            if (a < 10 || a > 14) return -1;
            op = 0xb0;
            a = control[a];
        } else if (type == 4) {
            if (a > 9 || pos == end) return -1;
            b = p[pos++];
            if (!a) program[ch] = b;
            else { op = 0xb0; a = control[a]; }
        } else return -1;
        if (a > 127 || b > 127) return -1;
        if (op) {
            out[count*2] = tick;
            out[count*2+1] = op | ch | a << 8 | b << 16 | patch << 24;
            ++count;
        }
        if (code & 128) {
            unsigned delay = 0, v;
            do {
                if (pos == end || delay > 84000/128) return -1;
                v = p[pos++];
                delay = delay*128 + (v & 127);
            } while (v & 128);
            tick += delay;
            if (tick > 84000) return -1;
        }
    }
    return -1;
}

void I_PlaySong(int handle, int loop) {
    if (handle < 0 || !(caps & D2_AUDIO_FM)) return;
    int bank = W_CheckNumForName("GENMIDI");
    if (bank < 0 || W_LumpLength(bank) < 8 + 175*36) return;
    const byte *song = W_CacheLumpNum(handle, PU_MUSIC);
    unsigned ticks, *events = malloc(32768*8);
    if (!events) return;
    int count = sequence(song, W_LumpLength(handle), events, &ticks);
    if (count > 0) {
        const byte *data = W_CacheLumpNum(bank, PU_CACHE);
        if (!memcmp(data, "#OPL_II#", 8)) {
            d2_fm_score desc = {handle | (loop ? D2_TRACK_LOOP : 0), 140, ticks,
                               (unsigned)(data+8), 175, (unsigned)events, count};
            d2_sys(D2_FM_PLAY, (int)&desc);
        }
    }
    free(events);
}

void I_PauseSong(int handle) {
    if (handle >= 0) d2_sys(D2_TRACK_CONTROL, D2_TRACK_PAUSE);
}

void I_ResumeSong(int handle) {
    if (handle >= 0) d2_sys(D2_TRACK_CONTROL, D2_TRACK_RESUME);
}

void I_StopSong(int handle) {
    if (handle >= 0) d2_sys(D2_TRACK_CONTROL, D2_TRACK_STOP);
}

void I_UnRegisterSong(int handle) { (void)handle; }
