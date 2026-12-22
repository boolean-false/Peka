/* Сетка консоли хранит маски локального шрифта по номеру, остальные знаки по коду */
#include "version.h"
#include "tty.h"
#include "pekfont.h"
#include <stdarg.h>

enum
{
    GLYPHS = sizeof(font) / 16,
    HISTORY = 12
};
static d2_cell screen[ROWS * COLS];
static const unsigned char palette[16][3] = {
    {23, 43, 48},
    {34, 59, 65},
    {35, 121, 118},
    {47, 88, 92},
    {150, 36, 28},
    {104, 48, 105},
    {139, 86, 20},
    {232, 237, 228},
    {151, 182, 176},
    {166, 188, 234},
    {156, 218, 194},
    {144, 212, 221},
    {255, 142, 120},
    {218, 180, 255},
    {255, 221, 143},
    {245, 176, 117}
};
static Terminal tty;
static int row, changed;
static char history[HISTORY][LINE];
static int total;

void reset_input(void)
{
    unsigned map[GLYPHS] = {0};
    for (unsigned i = 0; i < 95; i++)
        map[i] = 32 + i;
    for (unsigned i = 0; i < 64; i++)
        map[95 + i] = 0x410 + i;
    map[159] = 0x401;
    map[160] = 0x451;
    for (unsigned i = 0; i < 4; i++)
        map[161 + i] = 0x2190 + i;
    d2_charset(0, map, GLYPHS);
    d2_input_mode(D2_INPUT_ESCAPE);
    d2_text_mode(1);
    term_reset(&tty);
    changed = 1;
}

void console_init(void)
{
    reset_input();
    clear(PAPER);
}

void area(int x, int y, int w, int h, int ch, int attr)
{
    int local = local_glyph(ch);
    d2_cell cell = {local < 0 ? (unsigned)ch : (unsigned)(D2_LOCAL | local), 0, D2_INDEX | (attr & 15), D2_INDEX | (attr >> 4)};
    for (int i = y; i < y + h && i < ROWS; i++)
        for (int j = x; j < x + w && j < COLS; j++)
            if (i >= 0 && j >= 0)
                screen[i * COLS + j] = cell;
    changed = 1;
}

static d2_cell *advance(int wrapped)
{
    (void)wrapped;
    if (++row >= ROWS - 1)
    {
        memmove(screen, screen + COLS, (ROWS - 1) * COLS * sizeof(*screen));
        area(0, ROWS - 1, COLS, 1, ' ', PAPER);
        row--;
    }
    return screen + row * COLS + 1;
}

void clear(int attr)
{
    area(0, 0, COLS, ROWS, ' ', attr);
    row = 1;
    term_begin(&tty, COLS - 2, screen + COLS + 1, advance);
}

void at(int x, int y, const char *s, int attr)
{
    if (y < 0 || y >= ROWS || x < 0 || x >= COLS)
        return;
    d2_cell *line = screen + y * COLS;
    while (*s)
    {
        int ch = utf8_get(&s), n = cell_width(ch);
        if (x + n > COLS)
            break;
        term_put(line, x, COLS, ch, n, D2_INDEX | (attr & 15), D2_INDEX | (attr >> 4));
        x += n;
    }
    changed = 1;
}

void banner(int bg, const char *title)
{
    at(3, 1, D2_OS_NAME, ATTR(WHITE, bg));
    at(77 - cells_in(title), 1, title, ATTR(bg == BLUE ? ICE : GRAY, bg));
    area(3, 2, 74, 1, 0x2500, ATTR(bg == BLUE ? ICE : GRAY, bg));
}

void present(int x, int y)
{
    if (!changed)
        return;
    d2_unicode_screen(0, screen, font, GLYPHS, palette, x, y);
    changed = 0;
}

void output(const char *s, int color)
{
    term_write(&tty, s, strlen(s), color & 15, color >> 4);
    changed = 1;
}

void tty_write(const char *s, unsigned size)
{
    term_write(&tty, s, size, PAPER, BLACK);
    changed = 1;
}

void print(const char *fmt, ...)
{
    char text[768];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(text, sizeof(text), fmt, ap);
    va_end(ap);
    output(text, PAPER);
}

void status(int e)
{
    if (e < 0)
    {
        output(problem(e), PINK);
        output("\n", PAPER);
    }
}

static int wait_key(int power)
{
    for (;;)
    {
        int ch = d2_getkey();
        if (ch > 0)
            return ch;
#ifdef D2_KERNEL
        if (power && d2_sys(D2_MACHINE_POWER, D2_POWER_BUTTON) == 1)
            return D2_POWER_PRESSED;
        if (!scheduler())
            d2_sleep_ms(12);
#else
        (void)power;
        d2_sleep_ms(12);
#endif
    }
}

int key(void) { return wait_key(0); }

static int before(const char *s, int i)
{
    if (i > 0)
        do
        {
            i--;
        } while (i && (s[i] & 192) == 128);
    return i;
}

static int after(const char *s, int i)
{
    if (s[i])
        do
        {
            i++;
        } while ((s[i] & 192) == 128);
    return i;
}

static int read_line(const char *prefix, char *line, int remember, int cursor, int power)
{
    int len = strlen(line), skip = 0, hist = total;
    char saved[LINE] = {0};
    int start = cells_in(prefix) + 2;
    term_reset(&tty);
    if (tty.end)
        term_next(&tty);
    for (;;)
    {
        if (skip > cursor)
            skip = cursor;
        char tail = line[cursor];
        line[cursor] = 0;
        int n = cells_in(line + skip);
        while (start + n >= COLS - 1)
        {
            const char *q = line + skip;
            n -= cell_width(utf8_get(&q));
            skip = q - line;
        }
        line[cursor] = tail;
        area(0, row, COLS, 1, ' ', PAPER);
        at(1, row, prefix, WHITE);
        at(start, row, line + skip, PAPER);
        if (!d2_key_count())
            present(start + n, row);
        int ch = wait_key(power);
        if (ch == D2_POWER_PRESSED)
            return ch;
        if (ch == 9 && remember == 2)
        {
            area(0, row, COLS, 1, ' ', PAPER);
            tty.x = tty.end = 0;
            return D2_COMPLETE + cursor;
        }
        if (ch == 13)
        {
            if (len && remember && (!total || strcmp(history[(total - 1) % HISTORY], line)))
                strcpy(history[total++ % HISTORY], line);
            term_next(&tty);
            return len;
        }
        if (ch == 27 || ch == 3)
        {
            if (!remember)
            {
                term_next(&tty);
                return -1;
            }
            line[0] = 0;
            skip = cursor = len = 0;
            continue;
        }
        if (ch == D2_LEFT_ARROW)
            cursor = before(line, cursor);
        else if (ch == D2_RIGHT_ARROW)
            cursor = after(line, cursor);
        else if (ch == D2_HOME)
            cursor = 0;
        else if (ch == D2_END)
            cursor = len;
        else if (remember && ch == 12)
            clear(PAPER);
        else if (remember && (ch == D2_UP_ARROW || ch == D2_DOWN_ARROW))
        {
            if (hist == total)
                strcpy(saved, line);
            if (ch == D2_UP_ARROW && hist > 0 && hist > total - HISTORY)
                hist--;
            if (ch == D2_DOWN_ARROW && hist < total)
                hist++;
            strcpy(line, hist == total ? saved : history[hist % HISTORY]);
            cursor = len = strlen(line);
            skip = 0;
        }
        else if (ch == 8 || ch == D2_DELETE)
        {
            int a = ch == 8 ? before(line, cursor) : cursor;
            int b = ch == 8 ? cursor : after(line, cursor);
            memmove(line + a, line + b, len - b + 1);
            len -= b - a;
            cursor = a;
        }
        else if (ch >= 32 && ch <= 0x10ffff)
        {
            char bytes[4];
            int add = utf8_put(bytes, ch);
            if (len + add >= LINE)
                continue;
            memmove(line + cursor + add, line + cursor, len - cursor + 1);
            memcpy(line + cursor, bytes, add);
            cursor += add;
            len += add;
        }
    }
}

int prompt(const char *prefix, char *line, int remember)
{
    *line = 0;
    return read_line(prefix, line, remember, 0, 0);
}

int prompt_bar(const char *prefix, char *line)
{
    int saved = row;
    row = ROWS - 2;
    int n = prompt(prefix, line, 0);
    row = saved;
    return n;
}

int edit_line(const char *prefix, char *line, int cursor, int power)
{
    return read_line(prefix, line, 2, cursor, power);
}
