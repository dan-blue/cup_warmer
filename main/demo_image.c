#include "demo_image.h"
#include "epaper.h"
#include <string.h>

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
    {'A',{14,17,17,31,17,17,17}}, {'C',{14,17,16,16,16,17,14}},
    {'D',{30,17,17,17,17,17,30}}, {'E',{31,16,16,30,16,16,31}},
    {'I',{31,4,4,4,4,4,31}}, {'K',{17,18,20,24,20,18,17}},
    {'L',{16,16,16,16,16,16,31}}, {'M',{17,27,21,21,17,17,17}},
    {'O',{14,17,17,17,17,17,14}}, {'P',{30,17,17,30,16,16,16}},
    {'R',{30,17,17,30,20,18,17}}, {'S',{15,16,16,14,1,1,30}},
    {'Y',{17,17,10,4,4,4,4}}, {'2',{14,17,1,2,4,8,31}},
    {'3',{30,1,1,14,1,1,30}}, {'4',{2,6,10,18,31,2,2}},
    {'6',{14,16,16,30,17,17,14}}, {'-',{0,0,0,31,0,0,0}},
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
