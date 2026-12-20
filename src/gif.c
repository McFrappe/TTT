#include <stdlib.h>
#include <string.h>

#include "gif.h"

#define GIF_HEADER_LENGTH            6
#define GIF_SCREEN_DESCRIPTOR_LENGTH 7
#define GIF_IMAGE_DESCRIPTOR_LENGTH  9
#define GIF_MAX_CODES                4096
#define GIF_MAX_CODE_SIZE            12
#define GIF_EXTENSION                0x21
#define GIF_IMAGE                    0x2C
#define GIF_COLOR_TABLE_FLAG         0x80
#define GIF_COLOR_TABLE_SIZE_MASK    0x07
#define GIF_INTERLACE_FLAG           0x40

typedef struct reader {
    const uint8_t *data;
    size_t size, position;
} reader_t;

typedef struct lzw_table {
    uint16_t prefix[GIF_MAX_CODES];
    uint8_t suffix[GIF_MAX_CODES];
    uint8_t stack[GIF_MAX_CODES + 1];
} lzw_table_t;

static bool has_bytes(reader_t *reader, size_t count) {
    return reader->position + count <= reader->size;
}

static uint16_t read_u16(reader_t *reader, size_t offset) {
    return reader->data[offset] | (reader->data[offset + 1] << 8);
}

static bool read_color_table(reader_t *reader, uint8_t flags, gif_image_t *image) {
    if (!(flags & GIF_COLOR_TABLE_FLAG)) {
        return true;
    }

    size_t length = (2u << (flags & GIF_COLOR_TABLE_SIZE_MASK)) * 3;

    if (!has_bytes(reader, length)) {
        return false;
    }

    memcpy(image->palette, &reader->data[reader->position], length);
    reader->position += length;
    return true;
}

static bool skip_sub_blocks(reader_t *reader) {
    while (has_bytes(reader, 1)) {
        uint8_t length = reader->data[reader->position++];

        if (length == 0) {
            return true;
        }

        if (!has_bytes(reader, length)) {
            return false;
        }

        reader->position += length;
    }

    return false;
}

static size_t join_sub_blocks(reader_t *reader, uint8_t *dest) {
    size_t written = 0;

    while (has_bytes(reader, 1)) {
        uint8_t length = reader->data[reader->position++];

        if (length == 0 || !has_bytes(reader, length)) {
            break;
        }

        memcpy(&dest[written], &reader->data[reader->position], length);
        written += length;
        reader->position += length;
    }

    return written;
}

static int read_code(const uint8_t *in, size_t *bit, int code_size) {
    int code = 0;

    for (int i = 0; i < code_size; i++, (*bit)++) {
        code |= ((in[*bit / 8] >> (*bit % 8)) & 1) << i;
    }

    return code;
}

static bool decode_lzw(const uint8_t *in, size_t in_size, int min_code_size, uint8_t *out, size_t out_size) {
    if (min_code_size < 2 || min_code_size > 8) {
        return false;
    }

    lzw_table_t *table = malloc(sizeof(lzw_table_t));

    if (!table) {
        return false;
    }

    int clear = 1 << min_code_size;
    int end = clear + 1;
    int code_size = min_code_size + 1;
    int next = clear + 2;
    int previous = -1;
    uint8_t first = 0;
    size_t bit = 0;
    size_t written = 0;

    for (int i = 0; i < clear; i++) {
        table->prefix[i] = 0;
        table->suffix[i] = i;
    }

    while (written < out_size && bit + code_size <= in_size * 8) {
        int code = read_code(in, &bit, code_size);

        if (code == clear) {
            code_size = min_code_size + 1;
            next = clear + 2;
            previous = -1;
            continue;
        }

        if (code == end || code > next || (previous == -1 && code >= clear)) {
            break;
        }

        if (previous == -1) {
            first = table->suffix[code];
            out[written++] = first;
            previous = code;
            continue;
        }

        int current = code;
        int depth = 0;

        if (code == next) {
            table->stack[depth++] = first;
            current = previous;
        }

        while (current > end && depth < GIF_MAX_CODES) {
            table->stack[depth++] = table->suffix[current];
            current = table->prefix[current];
        }

        first = table->suffix[current];
        table->stack[depth++] = first;

        if (next < GIF_MAX_CODES) {
            table->prefix[next] = previous;
            table->suffix[next] = first;
            next++;

            if (next == (1 << code_size) && code_size < GIF_MAX_CODE_SIZE) {
                code_size++;
            }
        }

        while (depth > 0 && written < out_size) {
            out[written++] = table->stack[--depth];
        }

        previous = code;
    }

    free(table);
    return written == out_size;
}

static bool decode_frame(reader_t *reader, gif_image_t *image) {
    if (!has_bytes(reader, GIF_IMAGE_DESCRIPTOR_LENGTH + 1)) {
        return false;
    }

    size_t start = reader->position;
    image->width = read_u16(reader, start + 4);
    image->height = read_u16(reader, start + 6);
    uint8_t flags = reader->data[start + 8];
    reader->position += GIF_IMAGE_DESCRIPTOR_LENGTH;

    if (flags & GIF_INTERLACE_FLAG || image->width == 0 || image->height == 0) {
        return false;
    }

    if (!read_color_table(reader, flags, image) || !has_bytes(reader, 1)) {
        return false;
    }

    int min_code_size = reader->data[reader->position++];
    uint8_t *joined = malloc(reader->size - reader->position + 1);
    size_t pixel_count = (size_t)image->width * image->height;
    image->pixels = malloc(pixel_count);

    if (!joined || !image->pixels) {
        free(joined);
        gif_free(image);
        return false;
    }

    size_t joined_size = join_sub_blocks(reader, joined);
    bool decoded = decode_lzw(joined, joined_size, min_code_size, image->pixels, pixel_count);
    free(joined);

    if (!decoded) {
        gif_free(image);
    }

    return decoded;
}

bool gif_decode(const uint8_t *data, size_t size, gif_image_t *image) {
    reader_t reader = { .data = data, .size = size, .position = 0 };
    memset(image, 0, sizeof(gif_image_t));

    if (!has_bytes(&reader, GIF_HEADER_LENGTH + GIF_SCREEN_DESCRIPTOR_LENGTH) || memcmp(data, "GIF8", 4) != 0) {
        return false;
    }

    uint8_t screen_flags = data[GIF_HEADER_LENGTH + 4];
    reader.position = GIF_HEADER_LENGTH + GIF_SCREEN_DESCRIPTOR_LENGTH;

    if (!read_color_table(&reader, screen_flags, image)) {
        return false;
    }

    while (has_bytes(&reader, 1)) {
        uint8_t block = data[reader.position++];

        if (block == GIF_IMAGE) {
            return decode_frame(&reader, image);
        } else if (block == GIF_EXTENSION && has_bytes(&reader, 1)) {
            reader.position++;

            if (!skip_sub_blocks(&reader)) {
                return false;
            }
        } else {
            return false;
        }
    }

    return false;
}

void gif_free(gif_image_t *image) {
    free(image->pixels);
    image->pixels = NULL;
}
