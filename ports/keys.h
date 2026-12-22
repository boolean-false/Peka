/* Общие назначения клавиш для портов Doom и Quake */
static inline unsigned game_keys(void) {
    unsigned keys=d2_keyboard(),extra=d2_key_group(1);
    if (!extra) return keys;
#define DOWN(key) (extra & (1u << (D2_SCAN_##key-32)))
    if (DOWN(W)) keys|=D2_KEY_UP;
    if (DOWN(S)) keys|=D2_KEY_DOWN;
    if (DOWN(F) || DOWN(RIGHT_CTRL)) keys|=D2_KEY_CTRL;
    if (DOWN(M)) keys|=D2_KEY_ESCAPE;
    if (DOWN(Z) || DOWN(NUM_SUBTRACT)) keys|=D2_KEY_MINUS;
    if (DOWN(X) || DOWN(NUM_ADD)) keys|=D2_KEY_EQUALS;
    if (DOWN(P)) keys|=D2_KEY_PAUSE;
    if (DOWN(RIGHT_SHIFT)) keys|=D2_KEY_SHIFT;
    if (DOWN(RIGHT_ALT)) keys|=D2_KEY_ALT;
    if (DOWN(NUM_ENTER)) keys|=D2_KEY_ENTER;
#undef DOWN
    return keys;
}
