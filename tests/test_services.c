#define _POSIX_C_SOURCE 200809L
#include "parse/platform.h"
#ifndef _WIN32
#include <unistd.h>
#endif
#include "parse/services.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s (%s)\n", __LINE__, #x, SDL_GetError());                   \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(int argc, char **argv) {
    if (argc > 1 && !strcmp(argv[1], "--child")) {
        puts("child-output");
        fprintf(stderr, "child-error\n");
        return 7;
    }
    CHECK(SDL_Init(0));
    ParseJob job = {0};
    const char *args[] = {argv[0], "--child", NULL};
    CHECK(parse_job_start(&job, args) == PARSE_OK);
    int code = 0;
    bool done = false;
    for (int i = 0; i < 500; i++) {
        if (parse_job_poll(&job, &code)) {
            done = true;
            break;
        }
        SDL_Delay(10);
    }
    CHECK(done && code == 7);
    ParseString output = {0};
    CHECK(parse_job_output(&job, &output) == PARSE_OK && strstr(output.data, "child-output") &&
          strstr(output.data, "child-error"));
    parse_string_destroy(&output);
    parse_job_destroy(&job);
    const char *folder = "parse-dir-test";
    CHECK(SDL_CreateDirectory(folder));
    CHECK(parse_write_file("parse-dir-test/hello.txt", "hi", 2) == PARSE_OK);
    ParseEditor e;
    CHECK(parse_editor_init(&e) == PARSE_OK);
    ParseDirectory d = {0};
    ParseBuffer *original = parse_editor_view(&e)->buffer;
    bool opened = false;
    for (size_t limit = 0; limit < 100; ++limit) {
        parse_alloc_fail_after(limit);
        ParseStatus r = parse_directory_open(&d, &e, folder);
        parse_alloc_fail_after(SIZE_MAX);
        if (r == PARSE_OK) {
            opened = true;
            break;
        }
        CHECK(!d.buffer && e.buffers.len == 1 && parse_editor_view(&e)->buffer == original);
    }
    CHECK(opened && d.entries.len == 1);
    const ParseDirectoryEntry *v = parse_directory_entry(&d, 1);
    CHECK(v && !strcmp(v->name.data, "hello.txt"));
    CHECK(parse_buffer_generated(d.buffer) && !parse_buffer_dirty(d.buffer));
    CHECK(parse_buffer_replace(d.buffer, 0, 0, "x", 1) == PARSE_INVALID);
    ParseBuffer *listing = d.buffer;
    size_t count = e.buffers.len;
    CHECK(parse_write_file("parse-dir-test/aaa", "", 0) == PARSE_OK);
    CHECK(parse_directory_open(&d, &e, d.path.data) == PARSE_OK);
    CHECK(d.buffer == listing && e.buffers.len == count && d.entries.len == 2);
    CHECK(parse_buffer_line_at(listing, parse_editor_view(&e)->cursor) == 2);
    CHECK(SDL_RemovePath("parse-dir-test/aaa"));
    CHECK(SDL_CreateDirectory("parse-dir-test/empty"));
    CHECK(parse_directory_open(&d, &e, "parse-dir-test/empty") == PARSE_OK);
    CHECK(d.entries.len == 0 && parse_editor_view(&e)->cursor == 0);
    CHECK(parse_directory_open(&d, &e, "parse-dir-test/empty/..") == PARSE_OK);
    CHECK(d.buffer == listing && e.buffers.len == count && d.entries.len == 2);
    CHECK(SDL_RemovePath("parse-dir-test/empty"));
    parse_directory_destroy(&d);
    parse_editor_destroy(&e);
    CHECK(SDL_CreateDirectory("parse-dir-test/child"));
    CHECK(parse_write_file("parse-dir-test/child/data", "a\0b", 3) == PARSE_OK);
#ifndef _WIN32
    CHECK(symlink("..", "parse-dir-test/child/loop") == 0);
    CHECK(parse_directory_copy(folder, "parse-dir-copy") == PARSE_UNSUPPORTED);
    SDL_PathInfo info;
    CHECK(!SDL_GetPathInfo("parse-dir-copy", &info));
    CHECK(unlink("parse-dir-test/child/loop") == 0);
#endif
    CHECK(parse_directory_copy(folder, "parse-dir-copy") == PARSE_OK);
    CHECK(parse_directory_copy(folder, "parse-dir-copy") == PARSE_CONFLICT);
    CHECK(parse_read_file("parse-dir-copy/child/data", &output) == PARSE_OK && output.len == 3 &&
          !memcmp(output.data, "a\0b", 3));
    parse_string_destroy(&output);
    CHECK(SDL_RemovePath("parse-dir-copy/child/data"));
    CHECK(SDL_RemovePath("parse-dir-copy/child"));
    CHECK(SDL_RemovePath("parse-dir-copy/hello.txt"));
    CHECK(SDL_RemovePath("parse-dir-copy"));
    CHECK(SDL_RemovePath("parse-dir-test/child/data"));
    CHECK(SDL_RemovePath("parse-dir-test/child"));
    CHECK(SDL_RemovePath("parse-dir-test/hello.txt"));
    CHECK(SDL_RemovePath(folder));
    SDL_Quit();
    puts("Process and directory tests passed");
    return 0;
}
