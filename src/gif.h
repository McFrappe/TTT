#pragma once
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>

#define GIF_MAX_COLORS 256

typedef struct gif_image {
    uint16_t width, height;
    uint8_t palette[GIF_MAX_COLORS][3];
    uint8_t *pixels;
} gif_image_t;

bool gif_decode(const uint8_t *data, size_t size, gif_image_t *image);
void gif_free(gif_image_t *image);
