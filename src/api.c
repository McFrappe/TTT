#include "api.h"

#define API_ID "terminaltexttv"
#define URL_BUF_SIZE 256
#define RANGE_BUF_SIZE 16
#define MAX_PARALLEL_CONNECTIONS 8
#define POLL_TIMEOUT_MS 1000

static CURL *curl = NULL;
static CURLcode res_code = -1;
static char url_buf[URL_BUF_SIZE];

static size_t write_callback(void *data, size_t size, size_t nmemb, void *extra) {
    size_t realsize = size * nmemb;
    api_response_t *mem = extra;
    char *ptr = realloc(mem->data, mem->size + realsize + 1);

    if (ptr == NULL) {
        error_set_with_string(
            TTT_ERROR_OUT_OF_MEMORY,
            "ERROR: Failed to allocate memory for response text chunk"
        );
        return 0;
    }

    mem->data = ptr;
    memcpy(&(mem->data[mem->size]), data, realsize);
    mem->size += realsize;
    mem->data[mem->size] = 0;
    return realsize;
}

static void create_page_range(char *buf, size_t buf_size, uint16_t start, uint16_t end) {
    assert(buf != NULL);
    assert(buf_size != 0);

    if (end == 0) {
        snprintf(buf, buf_size, "%d", start);
    } else {
        snprintf(buf, buf_size, "%d-%d", start, end);
    }
}

/// @brief Creates the endpoint URL for a specific page or range
/// @param start the start of the range (may not be 0)
/// @param end the end of the range (0 means no range)
/// @return the endpoint URL for the page between start and end or only start if end is 0
static void create_endpoint_url(char *buf, size_t buf_size, uint16_t start, uint16_t end) {
    assert(start >= 0);
    char range[RANGE_BUF_SIZE];
    create_page_range(range, RANGE_BUF_SIZE, start, end);
    snprintf(
        buf,
        buf_size,
        "https://api.texttv.nu/api/get/%s?app=%s",
        range,
        API_ID
    );
}


static void set_request_options(CURL *handle, const char *url, api_response_t *response) {
    curl_easy_setopt(handle, CURLOPT_URL,           url);
    curl_easy_setopt(handle, CURLOPT_NOPROGRESS,    1L);
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_callback);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA,     response);
    curl_easy_setopt(handle, CURLOPT_USERAGENT,     "libcurl-agent/1.0");
}

static void save_finished_codes(CURLM *multi, CURL **handles, api_response_t *responses, size_t count) {
    CURLMsg *message;
    int remaining;

    while ((message = curl_multi_info_read(multi, &remaining))) {
        if (message->msg != CURLMSG_DONE) {
            continue;
        }

        for (size_t i = 0; i < count; i++) {
            if (handles[i] == message->easy_handle) {
                responses[i].code = message->data.result;
            }
        }
    }
}

void api_fetch_many(const char **urls, api_response_t *responses, size_t count) {
    if (!curl) {
        api_initialize();
    }

    CURLM *multi = curl_multi_init();
    CURL **handles = calloc(count, sizeof(CURL *));

    if (!multi || !handles) {
        for (size_t i = 0; i < count; i++) {
            responses[i] = (api_response_t){ .data = NULL, .size = 0, .code = CURLE_OUT_OF_MEMORY };
        }

        free(handles);
        curl_multi_cleanup(multi);
        return;
    }

    curl_multi_setopt(multi, CURLMOPT_MAX_TOTAL_CONNECTIONS, (long)MAX_PARALLEL_CONNECTIONS);

    for (size_t i = 0; i < count; i++) {
        responses[i] = (api_response_t){ .data = malloc(1), .size = 0, .code = CURLE_FAILED_INIT };
        handles[i] = curl_easy_init();

        if (handles[i]) {
            set_request_options(handles[i], urls[i], &responses[i]);
            curl_multi_add_handle(multi, handles[i]);
        }
    }

    int running = 1;

    while (running) {
        if (curl_multi_perform(multi, &running) != CURLM_OK) {
            break;
        }

        if (running) {
            curl_multi_poll(multi, NULL, 0, POLL_TIMEOUT_MS, NULL);
        }
    }

    save_finished_codes(multi, handles, responses, count);

    for (size_t i = 0; i < count; i++) {
        if (handles[i]) {
            curl_multi_remove_handle(multi, handles[i]);
            curl_easy_cleanup(handles[i]);
        }

        if (responses[i].code != CURLE_OK) {
            free(responses[i].data);
            responses[i].data = NULL;
            responses[i].size = 0;
        }
    }

    free(handles);
    curl_multi_cleanup(multi);
}

CURLcode api_fetch(const char *url, char **data, size_t *size) {
    if (!curl) {
        api_initialize();
    }

    api_response_t chunk = {
        // TODO: Allocate more memory at once to prevent unnecessary realloc's?
        .data = malloc(1),
        .size = 0
    };
    set_request_options(curl, url, &chunk);
    CURLcode code = curl_easy_perform(curl);

    if (code != CURLE_OK) {
        free(chunk.data);
        return code;
    }

    *data = chunk.data;
    *size = chunk.size;
    return code;
}

// TODO: Return error(s) and display in UI
static page_t *make_request(uint16_t start, uint16_t end) {
    assert(start != 0);
    create_endpoint_url(url_buf, URL_BUF_SIZE, start, end);
    char *data = NULL;
    size_t size = 0;
    res_code = api_fetch(url_buf, &data, &size);

    if (res_code != CURLE_OK) {
        error_set_with_string(TTT_ERROR_REQUEST_FAILED, curl_easy_strerror(res_code));
        return NULL;
    }

    page_t *page = parser_get_page(data, size);
    free(data);
    return page;
}

void api_initialize(void) {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    curl = curl_easy_init();

    if (!curl) {
        printf("Failed to initialize curl");
        exit(1);
    }
}

page_t *api_get_page(uint16_t page_id) {
    return make_request(page_id, 0);
}

void api_destroy(void) {
    // Valgrind detects memory that does not get free'd.
    // This seems to be a known issue (?)
    // https://stackoverflow.com/questions/11494950/memory-leak-from-curl-library
    // The errors in 'memtest' are hidden using a valrind suppression file.
    curl_easy_cleanup(curl);
    curl_global_cleanup();
}
