#ifndef PEKA_H
#define PEKA_H

#include "d2_vm.h"

enum {
    D2_SERIAL = 1, D2_PRESENT = 2, D2_BUTTONS = 3,
    D2_CLOCK_MS = 4, D2_KEYBOARD = 5, D2_RESOURCE_SIZE = 6, D2_RESOURCE_READ = 7,
    D2_PALETTE = 8, D2_PRESENT8 = 9, D2_SLEEP_MS = 10,
    D2_SOUND_LOAD = 11, D2_SOUND_PLAY = 12, D2_SOUND_ACTIVE = 13,
    D2_SOUND_STOP = 14, D2_SOUND_UPDATE = 15, D2_SOUND_PAN = 16,
    D2_TRACK_PLAY = 17, D2_TRACK_VOLUME = 18, D2_TRACK_CONTROL = 19, D2_AUDIO_CAPS = 20, D2_FM_PLAY = 21,
    D2_DEVICE_ENUM = 22, D2_DEVICE_REQUEST = 23,
    D2_BOOT = 24, D2_BOOT_DEVICE = 25, D2_PRESENT_FRAME = 26, D2_BIOS_SETTINGS = 27,
    D2_INPUT_MODE = 28, D2_MOUSE = 29, D2_TEXT = 30, D2_RTC = 31,
    D2_TASK = 32, D2_CALL = 33, D2_GRAPHICS = 34, D2_PCM_STREAM = 35, D2_RASTER = 36, D2_NET = 37,
    D2_FONT = 38, D2_MACHINE_POWER = 39, D2_CAPTURE = 40, D2_CRYPTO = 41, D2_SHARED = 42, D2_MACHINE_INFO = 43, D2_USB = 44,
    D2_POWER_BUTTON = 0, D2_POWER_OFF = 1, D2_RESTART = 2,
    D2_INPUT_ESCAPE = 1, D2_INPUT_POINTER = 2, D2_INPUT_RELATIVE = 4, D2_INPUT_MOTION = 8,
    D2_MOUSE_LEFT = 1, D2_MOUSE_RIGHT = 2, D2_MOUSE_MIDDLE = 4,
    D2_RGBA8 = 1, D2_INDEX8 = 2, D2_VIDEO_640_400 = 4,
    D2_VIDEO_MODES = 8, D2_VIDEO_TEXT = 16, D2_VIDEO_2D = 32,
    D2_VIDEO_CURSOR = 64, D2_VIDEO_DUAL = 128, D2_VIDEO_RASTER = 256,
    D2_AUDIO_PCM = 1, D2_AUDIO_PAN = 2, D2_AUDIO_TRACKS = 4, D2_AUDIO_FM = 8, D2_AUDIO_STREAM = 16, D2_AUDIO_INPUT = 32,
    D2_TRACK_LOOP = 65536, D2_TRACK_STOP = 0, D2_TRACK_PAUSE = 1,
    D2_TRACK_RESUME = 2, D2_TRACK_STATE = 3,
    D2_LEFT = 1, D2_RIGHT = 2, D2_ACTION = 4,
    D2_WIDTH = 320, D2_HEIGHT = 200, D2_SCREEN = 65536
};

typedef struct {
    d2_u32 flags, hz, ticks, bank, instruments, events, count;
} d2_fm_score;

/* Первая группа физических клавиш. Ctrl, Shift и Alt в ней левые */
enum {
    D2_KEY_UP = 1u << 0, D2_KEY_DOWN = 1u << 1, D2_KEY_LEFT = 1u << 2, D2_KEY_RIGHT = 1u << 3,
    D2_KEY_A = 1u << 4, D2_KEY_D = 1u << 5, D2_KEY_CTRL = 1u << 6, D2_KEY_SPACE = 1u << 7,
    D2_KEY_SHIFT = 1u << 8, D2_KEY_ENTER = 1u << 9, D2_KEY_ESCAPE = 1u << 10, D2_KEY_TAB = 1u << 11,
    D2_KEY_1 = 1u << 12, D2_KEY_2 = 1u << 13, D2_KEY_3 = 1u << 14, D2_KEY_4 = 1u << 15,
    D2_KEY_5 = 1u << 16, D2_KEY_6 = 1u << 17, D2_KEY_7 = 1u << 18,
    D2_KEY_Y = 1u << 19, D2_KEY_N = 1u << 20, D2_KEY_MINUS = 1u << 21, D2_KEY_EQUALS = 1u << 22,
    D2_KEY_PAUSE = 1u << 23, D2_KEY_ALT = 1u << 24, D2_KEY_BACKSPACE = 1u << 25,
    D2_KEY_F2 = 1u << 26, D2_KEY_F3 = 1u << 27, D2_KEY_F6 = 1u << 28,
    D2_KEY_F9 = 1u << 29, D2_KEY_F10 = 1u << 30
};

/* Номер физической клавиши. В каждой группе 31 бит */
enum {
    D2_SCAN_UP=1, D2_SCAN_DOWN, D2_SCAN_LEFT, D2_SCAN_RIGHT, D2_SCAN_A, D2_SCAN_D,
    D2_SCAN_LEFT_CTRL, D2_SCAN_SPACE, D2_SCAN_LEFT_SHIFT, D2_SCAN_ENTER, D2_SCAN_ESCAPE, D2_SCAN_TAB,
    D2_SCAN_1, D2_SCAN_2, D2_SCAN_3, D2_SCAN_4, D2_SCAN_5, D2_SCAN_6,
    D2_SCAN_7, D2_SCAN_Y, D2_SCAN_N, D2_SCAN_MINUS, D2_SCAN_EQUAL, D2_SCAN_PAUSE,
    D2_SCAN_LEFT_ALT, D2_SCAN_BACKSPACE, D2_SCAN_F2, D2_SCAN_F3, D2_SCAN_F6, D2_SCAN_F9,
    D2_SCAN_F10, D2_SCAN_W, D2_SCAN_S, D2_SCAN_F, D2_SCAN_M, D2_SCAN_Z,
    D2_SCAN_X, D2_SCAN_P, D2_SCAN_RIGHT_CTRL, D2_SCAN_RIGHT_SHIFT, D2_SCAN_RIGHT_ALT, D2_SCAN_NUM_ENTER,
    D2_SCAN_NUM_SUBTRACT, D2_SCAN_NUM_ADD, D2_SCAN_B, D2_SCAN_C, D2_SCAN_E, D2_SCAN_G,
    D2_SCAN_H, D2_SCAN_I, D2_SCAN_J, D2_SCAN_K, D2_SCAN_L, D2_SCAN_O,
    D2_SCAN_Q, D2_SCAN_R, D2_SCAN_T, D2_SCAN_U, D2_SCAN_V, D2_SCAN_8,
    D2_SCAN_9, D2_SCAN_0, D2_SCAN_F1, D2_SCAN_F4, D2_SCAN_F5, D2_SCAN_F7,
    D2_SCAN_F8, D2_SCAN_F11, D2_SCAN_F12, D2_SCAN_INSERT, D2_SCAN_HOME, D2_SCAN_END,
    D2_SCAN_DELETE, D2_SCAN_PAGE_UP, D2_SCAN_PAGE_DOWN, D2_SCAN_CAPS_LOCK, D2_SCAN_GRAVE_ACCENT, D2_SCAN_LEFT_BRACKET,
    D2_SCAN_RIGHT_BRACKET, D2_SCAN_BACKSLASH, D2_SCAN_SEMICOLON, D2_SCAN_APOSTROPHE, D2_SCAN_COMMA, D2_SCAN_PERIOD,
    D2_SCAN_SLASH, D2_SCAN_NUM_0, D2_SCAN_NUM_1, D2_SCAN_NUM_2, D2_SCAN_NUM_3, D2_SCAN_NUM_4,
    D2_SCAN_NUM_5, D2_SCAN_NUM_6, D2_SCAN_NUM_7, D2_SCAN_NUM_8, D2_SCAN_NUM_9, D2_SCAN_NUM_LOCK,
    D2_SCAN_NUM_MULTIPLY, D2_SCAN_NUM_DIVIDE, D2_SCAN_NUM_EQUAL, D2_SCAN_NUM_DECIMAL, D2_SCAN_PRINT_SCREEN, D2_SCAN_F13,
    D2_SCAN_F14, D2_SCAN_F15, D2_SCAN_F16, D2_SCAN_F17, D2_SCAN_F18, D2_SCAN_F19,
    D2_SCAN_F20, D2_SCAN_F21, D2_SCAN_F22, D2_SCAN_F23, D2_SCAN_F24, D2_SCAN_F25,
    D2_SCAN_LIMIT
};

#ifdef D2_NATIVE
extern d2_u32 d2_native_screen[D2_WIDTH * D2_HEIGHT];
#define D2_PIXELS d2_native_screen
#else
#define D2_PIXELS ((d2_u32 *)D2_SCREEN)
#endif

static inline int d2_present(void) {
#ifdef __D2CC__
    return d2_sys_buffer(D2_PRESENT, D2_SCREEN, D2_WIDTH * D2_HEIGHT * 4);
#else
    return d2_sys(D2_PRESENT, D2_SCREEN);
#endif
}
static inline int d2_palette(const void *rgb) { return d2_sys(D2_PALETTE, (int)(__UINTPTR_TYPE__)rgb); }
static inline int d2_present8(const void *pixels) { return d2_sys(D2_PRESENT8, (int)(__UINTPTR_TYPE__)pixels); }

/* Плотные строки. Для INDEX8 палитра из 256 троек RGB передаётся вместе с кадром */
static inline int d2_present_frame(d2_u32 width, d2_u32 height, d2_u32 format,
                                   const void *pixels, const void *palette) {
    d2_u32 frame[8]={32,1,width,height,format,(d2_u32)(__UINTPTR_TYPE__)pixels,
                     (d2_u32)(__UINTPTR_TYPE__)palette,0};
    return d2_sys(D2_PRESENT_FRAME, (int)(__UINTPTR_TYPE__)frame);
}

static inline int d2_buttons(void) { return d2_sys(D2_BUTTONS, 0); }
static inline unsigned d2_millis(void) { return (unsigned)d2_sys(D2_CLOCK_MS, 0); }
static inline int d2_sleep_ms(int ms) { return d2_sys(D2_SLEEP_MS, ms); }
enum {
    D2_LEFT_ARROW=0x110000, D2_RIGHT_ARROW, D2_UP_ARROW, D2_DOWN_ARROW,
    D2_HOME, D2_END, D2_DELETE, D2_PAGE_UP, D2_PAGE_DOWN,
    D2_F1, D2_F2, D2_F3, D2_F4, D2_F5, D2_F6, D2_F7, D2_F8, D2_F9, D2_F10
};
static inline int d2_text_mode(int on) { return d2_sys(D2_TEXT,on?-2:-1); }
static inline int d2_text_clipboard(void) { return d2_sys(D2_TEXT,-5); }
static inline int d2_getkey(void) { return d2_sys(D2_TEXT,0); }

static inline int d2_key_count(void) { return d2_sys(D2_TEXT,-3); }
/* Младшие 32 бита секунд UTC с 1970 года. Старшие биты возвращает подзапрос 1 */
static inline unsigned d2_epoch(void) { return (unsigned)d2_sys(D2_RTC,0); }
static inline unsigned d2_keyboard(void) { return (unsigned)d2_sys(D2_KEYBOARD, 0); }
static inline unsigned d2_key_group(unsigned group) {
    return group<4?(unsigned)d2_sys(D2_KEYBOARD,(int)group):0;
}
static inline int d2_key_down(unsigned key) {
    if (!key || key>=D2_SCAN_LIMIT) return 0;
    --key;
    int mask=d2_sys(D2_KEYBOARD,4+key/31);
    return mask>=0 && (mask&(1u<<(key%31)))!=0;
}
/* Положительное число - нажатие, отрицательное - отпускание. Ноль - очередь пуста */
static inline int d2_key_event(void) {
    int code=d2_sys(D2_KEYBOARD,-1);
    return code<=0?0:code>256?256-code:code;
}
static inline int d2_take_char(unsigned ch) {
    return ch && ch<=0x11001f && d2_sys(D2_TEXT,(int)ch)==1;
}
/* Координаты клика в кадре или смещение при захвате мыши игроком */
enum { D2_MOUSE_CTRL=1u<<16, D2_MOUSE_SHIFT=1u<<17 };
typedef struct { int x,y; d2_u32 buttons; int wheel; } d2_mouse_event;
static inline int d2_input_mode(unsigned mode) { return d2_sys(D2_INPUT_MODE, (int)mode); }
static inline int d2_master_volume(void) { return d2_sys(D2_AUDIO_CAPS,-1); }
static inline int d2_set_volume(unsigned percent) {
    return percent<=100?d2_sys(D2_AUDIO_CAPS,256+percent):-2;
}
/* Абсолютные координаты с захватом мыши на экране хоста */
static inline int d2_pointer_mode(unsigned flags,unsigned percent) {
    if ((flags!=10 && flags!=11) || percent<25 || percent>200) return -2;
    return d2_input_mode(flags | (percent<<8));
}
static inline int d2_mouse(d2_mouse_event *event) {
    return d2_sys(D2_MOUSE, (int)(__UINTPTR_TYPE__)event);
}
static inline int d2_sound_pan(unsigned handle, d2_u8 pan) {
    return d2_sys(D2_SOUND_PAN, (int)(handle | ((unsigned)pan << 16)));
}
static inline int d2_track_play(unsigned slot, int loop) {
    return d2_sys(D2_TRACK_PLAY, (int)(slot | (loop ? D2_TRACK_LOOP : 0)));
}
/* Поток стереопар S16LE. Нулевой результат означает заполненную очередь */
static inline int d2_pcm_write(unsigned rate, const short *samples, unsigned frames) {
    d2_u32 data[3] = {rate,(d2_u32)(__UINTPTR_TYPE__)samples,frames};
    return d2_sys(D2_PCM_STREAM, (int)(__UINTPTR_TYPE__)data);
}
static inline int d2_pcm_pending(void) { return d2_sys(D2_PCM_STREAM, -2); }
/* Запрос подтверждается игроком. Пока нет ответа, rate равен 0.
   Чтение возвращает число полных кадров S16LE, ошибки отрицательны */
static inline int d2_capture_open(void) { return d2_sys(D2_CAPTURE,-1); }
static inline int d2_capture_rate(void) { return d2_sys(D2_CAPTURE,-2); }
static inline int d2_capture_close(void) { return d2_sys(D2_CAPTURE,-3); }
static inline int d2_capture_channels(void) { return d2_sys(D2_CAPTURE,-4); }
static inline int d2_capture_lost(void) { return d2_sys(D2_CAPTURE,-5); }
static inline int d2_capture_read(short *samples,unsigned frames) {
    d2_u32 data[2] = {(d2_u32)(__UINTPTR_TYPE__)samples,frames};
    return d2_sys(D2_CAPTURE,(int)(__UINTPTR_TYPE__)data);
}
static inline int d2_pcm_close(void) { return d2_sys(D2_PCM_STREAM, -1); }
static inline void d2_putc(int ch) { (void)d2_sys(D2_SERIAL, ch); }

#endif
