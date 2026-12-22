/* Растровая эмблема PekOS, общая у установщика и рабочего стола */
#include "ui.h"

void logo(int x, int y, int z, int ink, int sun, int phase)
{
    static const unsigned short mark[] = {4088, 4094, 3591, 3587, 3587, 3591, 4094, 4088, 3584, 3584, 3584, 3584};
    for (int j = 0; j < 12; j++)
        for (int i = 0; i < 12; i++)
            if (mark[j] & (2048 >> i))
                rect(x + i * z, y + j * z, z, z, ink);
    for (int j = 0; j < min(phase, 3); j++)
    {
        int w = j ? 4 : 2;
        rect(x + (6 - w / 2) * z, y + (6 - min(3, phase) + j) * z, w * z, z, sun);
    }
    if (phase >= 4)
        rect(x + 5 * z, y + 9 * z, 5 * z, z, sun);
    if (phase >= 5)
        rect(x + 4 * z, y + 11 * z, 4 * z, z, sun);
}

void logotype(int x, int y, int z, int ink)
{
    static const unsigned char title[5][7] = {
        {62, 51, 51, 62, 48, 48, 48},
        {0, 0, 30, 51, 63, 48, 31},
        {48, 48, 51, 54, 60, 54, 51},
        {30, 51, 51, 51, 51, 51, 30},
        {31, 48, 48, 30, 3, 3, 62}
    };
    for (int i = 0; i < 5; i++)
        for (int j = 0; j < 7; j++)
            for (int k = 0; k < 6; k++)
                if (title[i][j] & (32 >> k))
                    rect(x + (i * 7 + k) * z, y + j * z, z, z, i ? ink : (ink == TERM_INK || theme == 1 ? ACCENT : 33));
}

void gull(int x, int y)
{
    static const char *rows[] = {
        "...............########",
        ".............##wwwwwwww##",
        "............#wwwwwwwwwwww#",
        "...........#wwwwwwwwwwwwww#",
        "...........#wwwwwwwwwwwwww#",
        "..........#wwwwwwww###wwww#",
        "..........#wwwwwwww#w#wwww####",
        "..........#wwwwwwww###wwww#yyy##",
        "..........#wwwwwwwwwwwwwww#ooooo#",
        ".........#wwwwwwwwwwrrrwww######",
        ".........#wwwwwwwwwwwwwww#",
        "........#wwwwwwwwwwwwwww#",
        ".......#wwwwwwwwwwwwwwow#",
        "......#wwwwwwwwwwwwwwowww#",
        ".....#ggggggggggwwwwowwww#",
        "##..#gggggggggggg#wowwwww#",
        "#g##ggggggggggggg#owwwwww#",
        ".#bbgggggggggggg#owwwwwww#",
        "..#bbbggggggggg########ww#",
        "..#bbbgggggggg#oyyyyyyo#w#",
        ".#bbb#########woooooooo#w#",
        "#####wwwwwwwww#ooo##ooo#w#",
        ".....#sssswwww#oooooooo##",
        "......##ssssss##########",
        "........#########oo###",
        "...........#o#...#o#",
        "...........#o##..#o##",
        "..........#oooo##oooo#",
        "..........############"};
    const char *legend = "#wsgbroy";
    static const unsigned char colors[] = {16, 21, 42, 36, 38, 24, 33, 19};
    for (int j = -4; j <= 4; j++)
    {
        int r = 44;
        while (r * r * 16 + j * j * 1936 > 16 * 1936)
            r--;
        rect(x + 50 - r, y + 86 + j, 2 * r + 1, 1, FAINT);
    }
    for (int j = 0; j < 29; j++)
    {
        const char *s = rows[j];
        for (int i = 0; s[i];)
        {
            int k = i;
            char ch = s[i++];
            while (s[i] == ch)
                i++;
            if (ch != '.')
                rect(x + k * 3, y + j * 3, (i - k) * 3, 3, colors[strchr(legend, ch) - legend]);
        }
    }
}

void heading(int x, int y, int w, const char *title)
{
    tile(x + 1, y + 1, w - 2, 24, ACCENT, 2);
    rect(x + 1, y + 20, w - 2, 4, ACCENT);
    rect(x + 1, y + 24, w - 2, 1, RIM);
    logo(x + 9, y + 6, 1, CAPTION, SEA, 5);
    label(x + 31, y + 5, title, CAPTION, w - 55, 0);
    tile(x + w - 22, y + 4, 18, 17, theme == 1 ? TINT : CANVAS, 2);
    for (int i = 0; i < 9; i++)
    {
        rect(x + w - 17 + i, y + 8 + i, 2, 2, INK);
        rect(x + w - 17 + i, y + 16 - i, 2, 2, INK);
    }
}
