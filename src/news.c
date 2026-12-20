#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>

#include "news.h"
#include "api.h"

#define STATE_DIR_NAME   "ttt"
#define STATE_FILE_NAME  "titles"
#define PATH_SIZE        1024

static const uint16_t news_pages[] = { TTT_PAGE_NEWS, TTT_PAGE_NEWS + 1 };

typedef struct line_state {
    char text[PAGE_COLS + 1];
    int column;
    int link_count;
    int link_start;
    int link_end;
    uint16_t link_href;
} line_state_t;

static void trim_title(char *text) {
    size_t start = strspn(text, " *");
    size_t length = strlen(text);

    while (length > start && (text[length - 1] == ' ' || text[length - 1] == '.')) {
        length--;
    }

    memmove(text, &text[start], length - start);
    text[length - start] = '\0';
}

static size_t save_line_title(line_state_t *line, news_title_t *titles, size_t count, size_t max) {
    if (count >= max || line->link_count != 1 || line->link_end != PAGE_COLS) {
        return count;
    }

    news_title_t *title = &titles[count];
    memcpy(title->text, line->text, line->link_start);
    title->text[line->link_start] = '\0';
    trim_title(title->text);
    title->page = line->link_href;
    return title->text[0] != '\0' ? count + 1 : count;
}

size_t news_get_titles(page_t *page, news_title_t *titles, size_t count, size_t max) {
    line_state_t line = { 0 };

    for (page_token_t *token = page->tokens; token; token = token->next) {
        const char *text = token->text ? token->text : "";

        if (token->type == PAGE_TOKEN_LINK) {
            line.link_count++;
            line.link_start = line.column;
            line.link_href = token->href;
        }

        for (const char *c = text; *c; c++) {
            line.text[line.column++] = *c;

            if (token->type == PAGE_TOKEN_LINK) {
                line.link_end = line.column;
            }

            if (line.column == PAGE_COLS) {
                count = save_line_title(&line, titles, count, max);
                memset(&line, 0, sizeof(line));
            }
        }
    }

    return count;
}

static bool get_state_path(char *path, bool create_dirs) {
    const char *state_home = getenv("XDG_STATE_HOME");
    const char *home = getenv("HOME");
    char dir[PATH_SIZE];

    if (state_home && state_home[0] != '\0') {
        snprintf(dir, PATH_SIZE, "%s/%s", state_home, STATE_DIR_NAME);
    } else if (home) {
        snprintf(dir, PATH_SIZE, "%s/.local/state/%s", home, STATE_DIR_NAME);
    } else {
        return false;
    }

    if (create_dirs) {
        for (char *slash = strchr(dir + 1, '/'); slash; slash = strchr(slash + 1, '/')) {
            *slash = '\0';
            mkdir(dir, 0755);
            *slash = '/';
        }

        if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
            return false;
        }
    }

    snprintf(path, PATH_SIZE, "%s/%s", dir, STATE_FILE_NAME);
    return true;
}

static size_t load_saved_titles(news_title_t *titles, size_t max) {
    char path[PATH_SIZE];
    FILE *file = get_state_path(path, false) ? fopen(path, "r") : NULL;
    size_t count = 0;

    if (!file) {
        return 0;
    }

    unsigned page;

    while (count < max && fscanf(file, "%u %40[^\n]\n", &page, titles[count].text) == 2) {
        titles[count].page = page;
        count++;
    }

    fclose(file);
    return count;
}

static bool save_titles(news_title_t *titles, size_t count) {
    char path[PATH_SIZE];
    FILE *file = get_state_path(path, true) ? fopen(path, "w") : NULL;

    if (!file) {
        return false;
    }

    for (size_t i = 0; i < count; i++) {
        fprintf(file, "%u %s\n", titles[i].page, titles[i].text);
    }

    return fclose(file) == 0;
}

static bool is_saved(news_title_t *title, news_title_t *saved, size_t saved_count) {
    for (size_t i = 0; i < saved_count; i++) {
        if (strcmp(title->text, saved[i].text) == 0) {
            return true;
        }
    }

    return false;
}

static size_t fetch_titles(news_title_t *titles) {
    size_t count = 0;

    for (size_t i = 0; i < sizeof(news_pages) / sizeof(news_pages[0]); i++) {
        page_t *page = api_get_page(news_pages[i]);

        if (!page || !page->tokens) {
            page_destroy(page);
            return 0;
        }

        count = news_get_titles(page, titles, count, NEWS_MAX_TITLES);
        page_destroy(page);
    }

    return count;
}

int news_print_updates(void) {
    news_title_t current[NEWS_MAX_TITLES];
    news_title_t saved[NEWS_MAX_TITLES];
    size_t current_count = fetch_titles(current);
    api_destroy();

    if (current_count == 0) {
        fprintf(stderr, "Could not get the news titles\n");
        return 1;
    }

    size_t saved_count = load_saved_titles(saved, NEWS_MAX_TITLES);
    int new_count = 0;

    for (size_t i = 0; i < current_count; i++) {
        if (!is_saved(&current[i], saved, saved_count)) {
            new_count++;
            printf("%d) %s [%u]\n", new_count, current[i].text, current[i].page);
        }
    }

    if (new_count == 0) {
        printf("No new news!\n");
    }

    if (!save_titles(current, current_count)) {
        fprintf(stderr, "Could not save the news titles\n");
        return 1;
    }

    return 0;
}
