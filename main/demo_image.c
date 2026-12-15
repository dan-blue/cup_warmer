#include "demo_image.h"
#include "epaper.h"
#include <string.h>
#include <stdio.h>

static uint8_t frame[EPAPER_BUFFER_SIZE];

// Landscape coordinates (250 x 122), rotated into native portrait RAM.
static void pixel(int x, int y)
{
    if (x < 0 || x >= 250 || y < 0 || y >= 122) return;
    int native_x = 121 - y;
    frame[x * EPAPER_STRIDE + native_x / 8] &= ~(0x80 >> (native_x % 8));
}

static void rectangle(int x, int y, int width, int height)
{
    for (int j = y; j < y + height; ++j)
        for (int i = x; i < x + width; ++i) pixel(i, j);
}

// Five-bit rows for a small uppercase alphabet authored for this demo.
static const struct { char c; uint8_t rows[7]; } font[] = {
    {'V',{17,17,17,17,17,10,4}}, {'*',{14,17,17,14,0,0,0}},
    {'B',{30,17,17,30,17,17,30}},
    {'A',{14,17,17,31,17,17,17}}, {'C',{14,17,16,16,16,17,14}},
    {'D',{30,17,17,17,17,17,30}}, {'E',{31,16,16,30,16,16,31}},
    {'I',{31,4,4,4,4,4,31}}, {'K',{17,18,20,24,20,18,17}},
    {'L',{16,16,16,16,16,16,31}}, {'M',{17,27,21,21,17,17,17}},
    {'O',{14,17,17,17,17,17,14}}, {'P',{30,17,17,30,16,16,16}},
    {'R',{30,17,17,30,20,18,17}}, {'S',{15,16,16,14,1,1,30}},
    {'Y',{17,17,10,4,4,4,4}}, {'2',{14,17,1,2,4,8,31}},
    {'3',{30,1,1,14,1,1,30}}, {'4',{2,6,10,18,31,2,2}},
    {'6',{14,16,16,30,17,17,14}}, {'-',{0,0,0,31,0,0,0}},
    {'F',{31,16,16,30,16,16,16}}, {'G',{14,17,16,23,17,17,15}},
    {'H',{17,17,17,31,17,17,17}}, {'N',{17,25,21,19,17,17,17}},
    {'T',{31,4,4,4,4,4,4}}, {'U',{17,17,17,17,17,17,14}},
    {'W',{17,17,17,21,21,27,17}}, {'0',{14,17,19,21,25,17,14}},
    {'1',{4,12,4,4,4,4,14}}, {'5',{31,16,16,30,1,1,30}},
    {'7',{31,1,2,4,8,8,8}}, {'8',{14,17,17,14,17,17,14}},
    {'9',{14,17,17,15,1,1,14}}, {'.',{0,0,0,0,0,12,12}},
    {'%',{25,25,2,4,8,19,19}},
};

static void text(int x, int y, const char *s, int scale)
{
    for (; *s; ++s, x += 6 * scale) {
        for (unsigned i = 0; i < sizeof(font) / sizeof(font[0]); ++i) {
            if (font[i].c != *s) continue;
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if (font[i].rows[row] & (16 >> col))
                        rectangle(x + col * scale, y + row * scale, scale, scale);
            break;
        }
    }
}

static void digit(int x, unsigned value)
{
    static const uint8_t segments[] = {0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    const int boxes[7][4] = {
        {5,0,24,5}, {29,5,5,19}, {29,29,5,19}, {5,48,24,5},
        {0,29,5,19}, {0,5,5,19}, {5,24,24,5},
    };
    for (int i = 0; i < 7; ++i)
        if (segments[value] & (1 << i))
            rectangle(x + boxes[i][0], 35 + boxes[i][1], boxes[i][2], boxes[i][3]);
}

void demo_image_draw(void)
{
    memset(frame, 0xff, sizeof(frame));
    rectangle(0, 0, 250, 2); rectangle(0, 120, 250, 2);
    rectangle(0, 0, 2, 122); rectangle(248, 0, 2, 122);
    text(60, 10, "ALARM CLOCK", 2);
    digit(32, 0); digit(75, 7);
    rectangle(119, 49, 6, 6); rectangle(119, 69, 6, 6);
    digit(137, 3); digit(180, 0);
    text(92, 94, "DEMO READY", 1);
    text(44, 108, "ESP32-C6  E-PAPER  SPI 4", 1);
}

const uint8_t *demo_image_buffer(void) { return frame; }

static void status_header(const display_values_t *values)
{
    text(11, 6, values->mode, 2);
    // Invert the mode strip to distinguish the selected mode from output state.
    for (int x = 0; x < 104; ++x) {
        for (int y = 0; y < 26; ++y) {
            const int native_x = EPAPER_WIDTH - 1 - y;
            frame[x * EPAPER_STRIDE + native_x / 8] ^= 0x80 >> (native_x % 8);
        }
    }
    text(243 - 12 * strlen(values->state), 6, values->state, 2);
    rectangle(104, 25, 146, 1);
}

// Draw tapered segments so adjacent strokes stay distinct on a one-bit panel.
static void large_digit(int x, int y, char c)
{
    static const uint8_t segments[] = {0x3f,0x06,0x5b,0x4f,0x66,0x6d,0x7d,0x07,0x7f,0x6f};
    if (c != '-' && (c < '0' || c > '9')) return;
    const unsigned mask = c == '-' ? 0x40 : segments[c - '0'];
    for (int i = 0; i < 7; ++i) {
        if (!(mask & (1 << i))) continue;
        for (int j = 0; j < 5; ++j) {
            const int inset = j < 2 ? 2 - j : j - 2;
            if (i == 0 || i == 3 || i == 6) {
                const int dy = i == 0 ? 0 : (i == 3 ? 36 : 18);
                rectangle(x + 3 + inset, y + dy + j, 17 - 2 * inset, 1);
            } else {
                const int dx = i == 1 || i == 2 ? 18 : 0;
                const int dy = i == 1 || i == 5 ? 3 : 21;
                rectangle(x + dx + j, y + dy + inset, 1, 17 - 2 * inset);
            }
        }
    }
}

static void base_reading(const char *value)
{
    const int advance = strlen(value) >= 5 ? 25 : 27;
    int width = 0;
    for (const char *p = value; *p; ++p) width += *p == '.' ? 9 : advance;
    int x = (142 - width - 22) / 2;
    for (const char *p = value; *p; ++p) {
        if (*p == '.') {
            rectangle(x, 83, 5, 5);
            x += 9;
        } else {
            large_digit(x, 47, *p);
            x += advance;
        }
    }
    text(x, 47, "*C", 2);
}

static void temperature_field(int top, const char *label, const char *number)
{
    text(153, top, label, 1);
    text(153, top + 11, number, 2);
    text(153 + 12 * strlen(number), top + 11, "*C", 2);
}

void status_image_draw(const display_values_t *values)
{
    memset(frame, 0xff, sizeof(frame));
    status_header(values);
    text(10, 34, "BASE", 1);
    base_reading(values->base);
    rectangle(142, 33, 1, 59);
    temperature_field(33, "TARGET", values->target);
    if (values->cup[0]) {
        temperature_field(66, values->cup_estimated ? "CUP EST" : "CUP PROBE", values->cup);
    } else {
        text(153, 66, "CUP PROBE", 1);
        text(153, 77, "--", 2);
    }

    rectangle(8, 98, 234, 1);
    text(8, 104, "PWM", 2);
    char percent[12];
    snprintf(percent, sizeof(percent), "%u%%", values->duty);
    text(244 - 12 * strlen(percent), 104, percent, 2);
    rectangle(52, 104, 134, 1);
    rectangle(52, 117, 134, 1);
    rectangle(52, 105, 1, 12);
    rectangle(185, 105, 1, 12);
    rectangle(54, 106, (130 * values->duty + 50) / 100, 10);
}
