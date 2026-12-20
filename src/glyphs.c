#include <stdio.h>
#include <stdlib.h>

#include "glyphs.h"
#include "gif.h"
#include "api.h"

#define GLYPH_URL_FORMAT      "https://l.texttv.nu/storage/chars/%u.gif"
#define GLYPH_URL_SIZE        64
#define GLYPH_CACHE_SIZE      1024
#define GLYPH_FAILED          -1
#define GLYPH_COLUMNS         2
#define GLYPH_ROWS            3
#define COLOR_DISTANCE_LIMIT  192
#define SEXTANT_FULL          63
#define SEXTANT_LEFT          21
#define SEXTANT_RIGHT         42
#define SEXTANT_FIRST         0x1FB00
#define BLOCK_FULL            0x2588
#define BLOCK_LEFT            0x258C
#define BLOCK_RIGHT           0x2590
#define UTF8_MAX_LENGTH       4

typedef struct glyph_entry {
    uint32_t id;
    int8_t mask;
} glyph_entry_t;

static glyph_entry_t cache[GLYPH_CACHE_SIZE];
static char utf8_buf[UTF8_MAX_LENGTH + 1];

static void get_background_rgb(page_token_attr_t bg, int rgb[3]) {
    rgb[0] = bg == PAGE_TOKEN_ATTR_BG_WHITE || bg == PAGE_TOKEN_ATTR_BG_YELLOW || bg == PAGE_TOKEN_ATTR_BG_RED ? 255 : 0;
    rgb[1] = bg == PAGE_TOKEN_ATTR_BG_WHITE || bg == PAGE_TOKEN_ATTR_BG_YELLOW || bg == PAGE_TOKEN_ATTR_BG_GREEN || bg == PAGE_TOKEN_ATTR_BG_CYAN ? 255 : 0;
    rgb[2] = bg == PAGE_TOKEN_ATTR_BG_WHITE || bg == PAGE_TOKEN_ATTR_BG_BLUE || bg == PAGE_TOKEN_ATTR_BG_CYAN ? 255 : 0;
}

static bool is_foreground_pixel(gif_image_t *image, int x, int y, int bg_rgb[3]) {
    uint8_t *color = image->palette[image->pixels[y * image->width + x]];
    int distance = abs(color[0] - bg_rgb[0]) + abs(color[1] - bg_rgb[1]) + abs(color[2] - bg_rgb[2]);
    return distance > COLOR_DISTANCE_LIMIT;
}

static int8_t get_sextant_mask(gif_image_t *image, page_token_attr_t bg) {
    int bg_rgb[3];
    get_background_rgb(bg, bg_rgb);
    int8_t mask = 0;

    for (int row = 0; row < GLYPH_ROWS; row++) {
        for (int column = 0; column < GLYPH_COLUMNS; column++) {
            int x = image->width * (2 * column + 1) / (2 * GLYPH_COLUMNS);
            int y = image->height * (2 * row + 1) / (2 * GLYPH_ROWS);

            if (is_foreground_pixel(image, x, y, bg_rgb)) {
                mask |= 1 << (row * GLYPH_COLUMNS + column);
            }
        }
    }

    return mask;
}

static int8_t load_mask(uint32_t id, page_token_attr_t bg) {
    char url[GLYPH_URL_SIZE];
    snprintf(url, GLYPH_URL_SIZE, GLYPH_URL_FORMAT, id);
    char *data = NULL;
    size_t size = 0;

    if (api_fetch(url, &data, &size) != CURLE_OK) {
        return GLYPH_FAILED;
    }

    gif_image_t image;
    int8_t mask = GLYPH_FAILED;

    if (gif_decode((uint8_t *)data, size, &image)) {
        mask = get_sextant_mask(&image, bg);
        gif_free(&image);
    }

    free(data);
    return mask;
}

static glyph_entry_t *find_entry(uint32_t id) {
    for (int i = 0; i < GLYPH_CACHE_SIZE; i++) {
        glyph_entry_t *entry = &cache[(id + i) % GLYPH_CACHE_SIZE];

        if (entry->id == id || entry->id == 0) {
            return entry;
        }
    }

    return NULL;
}

static uint32_t get_codepoint(int8_t mask) {
    if (mask == SEXTANT_FULL) {
        return BLOCK_FULL;
    } else if (mask == SEXTANT_LEFT) {
        return BLOCK_LEFT;
    } else if (mask == SEXTANT_RIGHT) {
        return BLOCK_RIGHT;
    }

    return SEXTANT_FIRST + mask - 1 - (mask > SEXTANT_LEFT) - (mask > SEXTANT_RIGHT);
}

static const char *encode_utf8(uint32_t codepoint) {
    if (codepoint < 0x10000) {
        utf8_buf[0] = 0xE0 | (codepoint >> 12);
        utf8_buf[1] = 0x80 | ((codepoint >> 6) & 0x3F);
        utf8_buf[2] = 0x80 | (codepoint & 0x3F);
        utf8_buf[3] = '\0';
    } else {
        utf8_buf[0] = 0xF0 | (codepoint >> 18);
        utf8_buf[1] = 0x80 | ((codepoint >> 12) & 0x3F);
        utf8_buf[2] = 0x80 | ((codepoint >> 6) & 0x3F);
        utf8_buf[3] = 0x80 | (codepoint & 0x3F);
        utf8_buf[4] = '\0';
    }

    return utf8_buf;
}

const char *glyphs_get(uint32_t id, page_token_attr_t bg) {
    glyph_entry_t *entry = find_entry(id);
    int8_t mask;

    if (entry && entry->id == id) {
        mask = entry->mask;
    } else {
        mask = load_mask(id, bg);

        if (entry) {
            entry->id = id;
            entry->mask = mask;
        }
    }

    if (mask == GLYPH_FAILED) {
        return NULL;
    } else if (mask == 0) {
        return " ";
    }

    return encode_utf8(get_codepoint(mask));
}
