#include "parse/buffer.h"
#include "parse/platform.h"
#include <stdlib.h>
#include <string.h>
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "%s:%d %s\n", __FILE__, __LINE__, #c);                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    ParseBuffer *b = parse_buffer_create();
    CHECK(b);
    ParseString s = {0};
    char ref[4096] = {0};
    size_t len = 0;
    const char mixed[] = "e\xcc\x81界👩‍💻🇵🇰\r\nA";
    size_t end = sizeof mixed - 4;
    CHECK(!parse_buffer_replace(b, 0, 0, mixed, sizeof mixed - 1));
    CHECK(parse_buffer_column(b, end) == 4 && parse_buffer_column(b, end + 3) == 1);
    CHECK(parse_utf8_last_cluster(mixed, end) == end - 8);
    CHECK(parse_utf8_last_cluster(mixed, end - 8) == 6);
    CHECK(parse_utf8_last_cluster(mixed, end + 2) == end);
    CHECK(!parse_buffer_undo(b, NULL));
    srand(9);
    for (int t = 0; t < 5000; t++) {
        size_t at = (size_t)rand() % (len + 1),
               del = len - at ? (size_t)rand() % ((len - at < 6 ? len - at : 6) + 1) : 0;
        char ins[4];
        size_t n = (size_t)rand() % 4;
        for (size_t i = 0; i < n; i++)
            ins[i] = (char)((rand() % 4 == 0) ? '\n' : 'a' + rand() % 26);
        if (len - del + n >= sizeof ref)
            continue;
        CHECK(parse_buffer_replace(b, at, del, ins, n) == PARSE_OK);
        memmove(ref + at + n, ref + at + del, len - at - del);
        memcpy(ref + at, ins, n);
        len = len - del + n;
        CHECK(parse_buffer_copy(b, 0, parse_buffer_size(b), &s) == PARSE_OK && s.len == len &&
              !memcmp(s.data, ref, len));
        size_t lines = 1;
        for (size_t i = 0; i < len; i++)
            if (ref[i] == '\n') {
                CHECK(parse_buffer_line_start(b, lines) == i + 1);
                lines++;
            }
        CHECK(parse_buffer_line_count(b) == lines);
        if (t % 13 == 0 && (n || del)) {
            CHECK(parse_buffer_undo(b, NULL) == PARSE_OK);
            CHECK(parse_buffer_redo(b, NULL) == PARSE_OK);
            CHECK(parse_buffer_copy(b, 0, len, &s) == PARSE_OK && !memcmp(s.data, ref, len));
        }
    }
    parse_buffer_destroy(b);
    b = parse_buffer_create();
    CHECK(parse_buffer_replace(b, 0, 0, "a\xcc\x81\r\n\xc3\xa9", 7) == PARSE_OK);
    CHECK(parse_buffer_snap(b, 1, true) == 3 && parse_buffer_snap(b, 1, false) == 0);
    CHECK(parse_buffer_snap(b, 2, true) == 3 && parse_buffer_snap(b, 2, false) == 0);
    CHECK(parse_buffer_snap(b, 3, false) == 3 && parse_buffer_snap(b, 3, true) == 3);
    CHECK(parse_buffer_snap(b, 4, true) == 5 && parse_buffer_snap(b, 4, false) == 3);
    CHECK(parse_buffer_snap(b, 6, true) == 7 && parse_buffer_snap(b, 6, false) == 5);
    CHECK(parse_buffer_snap(b, SIZE_MAX, true) == 7);
    CHECK(parse_buffer_next(b, 0) == 3);
    CHECK(parse_buffer_next(b, 3) == 5);
    CHECK(parse_buffer_prev(b, 5) == 3);
    CHECK(parse_buffer_replace(b, 6, 0, "x", 1) == PARSE_INVALID);
    CHECK(parse_buffer_replace(b, 0, 0, "\xff", 1) == PARSE_INVALID);
    CHECK(parse_buffer_save(b, "parse-buffer-test.txt") == PARSE_OK && !parse_buffer_dirty(b));
    CHECK(parse_buffer_replace(b, 0, 0, "x", 1) == PARSE_OK && parse_buffer_dirty(b));
    CHECK(parse_buffer_undo(b, NULL) == PARSE_OK && !parse_buffer_dirty(b));
    CHECK(parse_buffer_open(b, "parse-buffer-test.txt") == PARSE_OK);
    CHECK(parse_buffer_copy(b, 0, 7, &s) == PARSE_OK && s.len == 7);
    parse_alloc_fail_after(0);
    CHECK(parse_buffer_replace(b, 0, 0, "x", 1) == PARSE_NOMEM);
    parse_alloc_fail_after(SIZE_MAX);
    CHECK(parse_buffer_size(b) == 7);
    CHECK(parse_buffer_type(b, 7, "one", 3, false) == PARSE_OK);
    CHECK(parse_buffer_type(b, 10, "\xc3\xa9", 2, true) == PARSE_OK);
    CHECK(parse_buffer_undo(b, NULL) == PARSE_OK && parse_buffer_size(b) == 7);
    CHECK(parse_buffer_redo(b, NULL) == PARSE_OK && parse_buffer_size(b) == 12);
    CHECK(parse_buffer_type(b, 12, "!", 1, true) == PARSE_OK);
    CHECK(parse_buffer_save(b, NULL) == PARSE_OK);
    CHECK(parse_buffer_type(b, 13, "more", 4, true) == PARSE_OK);
    CHECK(parse_buffer_undo(b, NULL) == PARSE_OK && !parse_buffer_dirty(b));
    CHECK(parse_buffer_size(b) == 13);
    CHECK(parse_buffer_type(b, 13, "abcdefghijklmno", 15, false) == PARSE_OK);
    parse_alloc_fail_after(0);
    CHECK(parse_buffer_type(b, 28, "p", 1, true) == PARSE_NOMEM);
    parse_alloc_fail_after(SIZE_MAX);
    CHECK(parse_buffer_size(b) == 28 && parse_buffer_undo(b, NULL) == PARSE_OK);
    CHECK(parse_buffer_size(b) == 13 && !parse_buffer_dirty(b));
    CHECK(!strcmp(parse_buffer_mode(b), "text"));
    CHECK(parse_buffer_save(b, "mode-test.py") == PARSE_OK);
    CHECK(!strcmp(parse_buffer_mode(b), "python"));
    CHECK(parse_buffer_set_mode(b, "example-mode") == PARSE_OK);
    CHECK(parse_buffer_set_mode(b, "bad name") == PARSE_INVALID);
    CHECK(!strcmp(parse_buffer_mode(b), "example-mode") && !parse_buffer_dirty(b));
    CHECK(parse_buffer_set_mode(b, "auto") == PARSE_OK && !strcmp(parse_buffer_mode(b), "python"));
    CHECK(!parse_buffer_replace(b, 0, 1, "z", 1));
    CHECK(!parse_buffer_check_disk(b));
    CHECK(!parse_write_file("mode-test.py", "modified file", 13));
    CHECK(parse_buffer_check_disk(b) == PARSE_CONFLICT);
    CHECK(parse_buffer_save(b, NULL) == PARSE_CONFLICT && parse_buffer_dirty(b));
    CHECK(!parse_read_file("mode-test.py", &s) && !strcmp(s.data, "modified file"));
    CHECK(parse_buffer_save(b, "parse-buffer-test.txt") == PARSE_CONFLICT);
    CHECK(!strcmp(parse_buffer_path(b), "mode-test.py"));
    CHECK(!remove("mode-test.py"));
    CHECK(parse_buffer_save(b, NULL) == PARSE_CONFLICT && parse_buffer_dirty(b));
    CHECK(!parse_buffer_save(b, "recovered.txt") && !parse_buffer_dirty(b));
    CHECK(!remove("recovered.txt"));
    remove("parse-buffer-test.txt");
    parse_string_destroy(&s);
    parse_buffer_destroy(b);
    b = parse_buffer_create();
    CHECK(b && !parse_buffer_replace(b, 0, 0, "abc", 3));
    ParseMarker *left = parse_marker_create(b, 1, false);
    ParseMarker *right = parse_marker_create(b, 1, true);
    ParseMarker *tail = parse_marker_create(b, 3, true);
    CHECK(left && right && tail && !parse_marker_create(b, 4, false));
    CHECK(!parse_buffer_replace(b, 1, 0, "xy", 2));
    CHECK(parse_marker_position(left) == 1 && parse_marker_position(right) == 3 &&
          parse_marker_position(tail) == 5);
    CHECK(!parse_buffer_undo(b, NULL) && parse_marker_position(right) == 1 &&
          parse_marker_position(tail) == 3);
    parse_marker_destroy(right);
    CHECK(!parse_buffer_redo(b, NULL) && parse_marker_position(left) == 1);
    CHECK(!parse_buffer_generate(b, "*test*", "", 0));
    CHECK(parse_marker_position(tail) == SIZE_MAX);
    parse_marker_destroy(tail);
    parse_buffer_destroy(b);
    CHECK(parse_marker_position(left) == SIZE_MAX);
    parse_marker_destroy(left);
    b = parse_buffer_create();
    CHECK(b);
    const char clusters[] = "👩‍💻e\xcc\x81🇵🇰";
    for (size_t i = 0; i < 400; i++)
        CHECK(!parse_string_append(&s, clusters, sizeof clusters - 1));
    CHECK(!parse_buffer_replace(b, 0, 0, s.data, s.len));
    parse_alloc_fail_after(0);
    CHECK(parse_buffer_column(b, s.len) == 1200);
    parse_alloc_fail_after(SIZE_MAX);
    size_t pos = s.len;
    for (size_t i = 1200; i; i--) {
        CHECK(parse_buffer_column(b, pos) == i);
        size_t prev = parse_buffer_prev(b, pos);
        CHECK(parse_buffer_next(b, prev) == pos);
        CHECK(parse_buffer_snap(b, prev + 1, false) == prev);
        pos = prev;
    }
    CHECK(pos == 0);
    size_t at = 128 * (sizeof clusters - 1);
    CHECK(!parse_buffer_replace(b, at, 0, "\xcc\x81", 2));
    CHECK(parse_buffer_column(b, s.len + 2) == 1200);
    CHECK(parse_buffer_snap(b, at, true) == at + 2);
    CHECK(!parse_buffer_replace(b, at + 2, 0, "\r\n", 2));
    CHECK(parse_buffer_prev(b, at + 4) == at + 2);
    CHECK(parse_buffer_column(b, s.len + 4) == 816);
    CHECK(!parse_buffer_undo(b, NULL) && parse_buffer_column(b, s.len + 2) == 1200);
    CHECK(!parse_buffer_undo(b, NULL) && parse_buffer_column(b, s.len) == 1200);
    parse_string_destroy(&s);
    parse_buffer_destroy(b);
    puts("buffer randomized and Unicode tests passed");
    return 0;
}
