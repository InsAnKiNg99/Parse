#include "parse/editor.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    ParseEditor e;
    CHECK(parse_editor_init(&e) == PARSE_OK);
    CHECK(parse_editor_insert(&e, "abc\nxyz", 7) == PARSE_OK);
    CHECK(parse_editor_split(&e, true) == PARSE_OK && e.view_count == 2);
    CHECK(e.views[0].buffer == e.views[1].buffer);
    CHECK(parse_editor_insert(&e, "!", 1) == PARSE_OK && e.views[1].cursor == 8);
    CHECK(parse_editor_command(&e, "undo", NULL) == PARSE_OK);
    CHECK(parse_buffer_size(e.views[0].buffer) == 7);
    CHECK(parse_editor_command(&e, "new-buffer", NULL) == PARSE_OK && e.buffers.len == 2);
    CHECK(parse_editor_switch(&e, 0) == PARSE_OK);
    CHECK(parse_editor_command(&e, "search", "xyz") == PARSE_OK &&
          parse_editor_view(&e)->cursor == 7);
    bool handled;
    const char *cmd;
    CHECK(parse_editor_key(&e, "C-x", &handled, &cmd) == PARSE_OK && handled && !cmd);
    CHECK(parse_editor_key(&e, "2", &handled, &cmd) == PARSE_OK && handled &&
          !strcmp(cmd, "split-window-below"));
    CHECK(parse_editor_option(&e, "line-numbers", "relative") == PARSE_OK &&
          e.numbers == PARSE_NUMBERS_RELATIVE);
    CHECK(parse_editor_option(&e, "font-size", "100") == PARSE_INVALID);
    CHECK(parse_editor_close_view(&e) == PARSE_OK && e.view_count == 1);
    parse_editor_destroy(&e);
    puts("editor tests passed");
    return 0;
}
