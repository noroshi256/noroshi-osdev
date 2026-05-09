#pragma once

#define COLOR_BLACK   0
#define COLOR_BLUE    1
#define COLOR_GREEN   2
#define COLOR_CYAN    3
#define COLOR_RED     4
#define COLOR_MAGENTA 5
#define COLOR_BROWN   6
#define COLOR_GRAY    7
#define COLOR_WHITE   15

#define make_color(fg, bg) ((bg << 4) | fg)

void vga_clear(void);
void vga_putchar(char c, unsigned char color);
void vga_print(const char* str, unsigned char color);
void vga_print_ln(const char* str, unsigned char color);
void vga_print_dec(unsigned int n, unsigned char color);
void vga_print_hex(unsigned int n, unsigned char color);
