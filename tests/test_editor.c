#include "parse/editor.h"
#include "parse/platform.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
static int calls;
static ParseStatus recursive(ParseEditor *e, const char *path) {
    calls++;
    if (!strcmp(path, "hook-test.txt") && e->running_after_save)
        return parse_editor_command(e, "save-buffer", NULL);
    return PARSE_OK;
}
int main(void) {
    ParseEditor e;
    CHECK(parse_editor_init(&e) == PARSE_OK);
    CHECK(parse_editor_insert(&e, "abc\nxyz", 7) == PARSE_OK);
    CHECK(parse_editor_split(&e, true) == PARSE_OK && e.view_count == 2);
    CHECK(e.views[0].buffer == e.views[1].buffer);
    CHECK(parse_editor_insert(&e, "!", 1) == PARSE_OK && e.views[1].cursor == 8);
    CHECK(parse_editor_command(&e, "undo", NULL) == PARSE_OK);
    CHECK(parse_buffer_size(e.views[0].buffer) == 7);
    e.views[0].cursor = 0;
    e.views[1].cursor = 5;
    e.views[1].mark = 4;
    e.views[1].selecting = true;
    CHECK(parse_editor_type(&e, "x", 1, false) == PARSE_OK);
    CHECK(parse_editor_type(&e, "y", 1, true) == PARSE_OK);
    CHECK(e.views[1].cursor == 7 && e.views[1].mark == 6);
    CHECK(parse_editor_command(&e, "undo", NULL) == PARSE_OK);
    CHECK(e.views[0].cursor == 0 && e.views[1].cursor == 5 && e.views[1].mark == 4 &&
          e.views[1].selecting);
    CHECK(parse_editor_command(&e, "redo", NULL) == PARSE_OK);
    CHECK(e.views[0].cursor == 2 && e.views[1].cursor == 7 && e.views[1].mark == 6);
    CHECK(parse_editor_command(&e, "undo", NULL) == PARSE_OK);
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
    CHECK(parse_editor_bind(&e, "C-j", "save-buffer") == PARSE_OK);
    CHECK(parse_editor_bind_mode(&e, "scheme", "C-j e", "eval-buffer") == PARSE_OK);
    CHECK(parse_editor_command(&e, "mode", "scheme") == PARSE_OK);
    CHECK(parse_editor_key(&e, "C-j", &handled, &cmd) == PARSE_OK && handled && !cmd);
    CHECK(parse_editor_key(&e, "e", &handled, &cmd) == PARSE_OK && !strcmp(cmd, "eval-buffer"));
    CHECK(parse_editor_command(&e, "mode", "auto") == PARSE_OK);
    CHECK(parse_editor_key(&e, "C-j", &handled, &cmd) == PARSE_OK && !strcmp(cmd, "save-buffer"));
    CHECK(parse_editor_bind_mode(&e, "auto", "C-j", "save-buffer") == PARSE_INVALID);
    ParseString option = {0};
    CHECK(parse_editor_get_option(&e, "line-numbers", &option) == PARSE_OK &&
          !strcmp(option.data, "relative"));
    CHECK(parse_editor_get_option(&e, "unknown", &option) == PARSE_NOTFOUND);
    parse_string_destroy(&option);
    ParseCommand hook = {"recursive", "Test a recursive save", recursive};
    CHECK(parse_editor_register(&e, &hook) == PARSE_OK);
    CHECK(parse_editor_after_save(&e, "unknown") == PARSE_NOTFOUND);
    CHECK(parse_editor_after_save(&e, "save-buffer") == PARSE_CONFLICT);
    CHECK(parse_editor_after_save(&e, "recursive") == PARSE_OK);
    CHECK(parse_editor_command(&e, "save-buffer", NULL) == PARSE_INVALID && !calls);
    CHECK(parse_editor_command(&e, "save-buffer", "hook-test.txt") == PARSE_OK);
    CHECK(calls == 1 && !e.running_after_save && strstr(e.message.data, "failed"));
    CHECK(parse_editor_after_save(&e, NULL) == PARSE_OK);
    CHECK(parse_editor_command(&e, "save-buffer", NULL) == PARSE_OK && calls == 1);
    CHECK(!parse_editor_split(&e, true));
    CHECK(!parse_write_file("hook-test.txt", "ok", 2));
    CHECK(!parse_editor_command(&e, "revert-buffer", NULL));
    CHECK(!e.views[0].cursor && !e.views[1].cursor && parse_buffer_size(e.views[1].buffer) == 2);
    CHECK(!parse_editor_insert(&e, "a", 1));
    CHECK(parse_editor_command(&e, "kill-buffer", NULL) == PARSE_CONFLICT);
    CHECK(parse_editor_command(&e, "revert-buffer", NULL) == PARSE_CONFLICT);
    CHECK(!parse_editor_command(&e, "undo", NULL));
    size_t count = e.buffers.len;
    CHECK(!parse_editor_command(&e, "kill-buffer", NULL));
    CHECK(e.views[0].buffer == e.views[1].buffer && e.buffers.len == (count > 1 ? count - 1 : 1));
    parse_editor_destroy(&e);
    CHECK(!parse_editor_init(&e));
    parse_alloc_fail_after(0);
    CHECK(parse_editor_command(&e, "kill-buffer", NULL) == PARSE_NOMEM);
    parse_alloc_fail_after(SIZE_MAX);
    CHECK(!parse_editor_command(&e, "kill-buffer", NULL) && e.buffers.len == 1);
    ParseBuffer *output = NULL;
    parse_alloc_fail_after(0);
    CHECK(parse_editor_output(&e, &output, "*build*", "test", 4) == PARSE_NOMEM);
    parse_alloc_fail_after(SIZE_MAX);
    CHECK(!output && e.buffers.len == 1);
    ParseBuffer *input = parse_editor_view(&e)->buffer;
    CHECK(parse_editor_output(&e, &input, "*build*", "test", 4) == PARSE_INVALID);
    CHECK(!parse_editor_output(&e, &output, "*build*", "test", 4));
    CHECK(!parse_editor_split(&e, false));
    e.views[1].cursor = 4;
    uint64_t id = parse_buffer_id(output);
    CHECK(!parse_editor_output(&e, &output, "*build*", "x", 1));
    CHECK(parse_buffer_id(output) != id && !e.views[1].cursor && e.buffers.len == 2);
    CHECK(parse_editor_command(&e, "kill-buffer", NULL) == PARSE_UNSUPPORTED);
    CHECK(!parse_editor_switch(&e, 0));
    CHECK(!parse_editor_insert(&e, "text", 4));
    e.views[e.active].cursor = 2;
    CHECK(!parse_editor_switch(&e, 1));
    CHECK(!parse_editor_switch(&e, 0) && parse_editor_view(&e)->cursor == 2);
    remove("hook-test.txt");
    parse_editor_destroy(&e);
    CHECK(!parse_editor_init(&e));
    ParseView *unicode = parse_editor_view(&e);
    CHECK(!parse_editor_insert(&e, "e\xcc\x81x", 4));
    CHECK(!parse_editor_command(&e, "search", "e"));
    CHECK(unicode->mark == 0 && unicode->cursor == 3);
    CHECK(!parse_editor_command(&e, "search", "\xcc\x81"));
    CHECK(unicode->mark == 0 && unicode->cursor == 3);
    CHECK(!parse_editor_delete(&e, false) && parse_buffer_size(unicode->buffer) == 1);
    CHECK(!parse_editor_command(&e, "undo", NULL));
    parse_editor_destroy(&e);
    CHECK(!parse_editor_init(&e));
    unicode = parse_editor_view(&e);
    CHECK(!parse_editor_insert(&e, "\xcc\x81x", 3));
    unicode->cursor = 0;
    CHECK(!parse_editor_split(&e, true));
    CHECK(!parse_editor_type(&e, "e", 1, false));
    CHECK(e.views[0].cursor == 3 && e.views[1].cursor == 3);
    CHECK(!parse_editor_command(&e, "undo", NULL));
    CHECK(!parse_editor_command(&e, "redo", NULL) && parse_editor_view(&e)->cursor == 3);
    parse_editor_destroy(&e);
    CHECK(!parse_editor_init(&e));
    const char *file = "parse-create-test.txt";
    remove(file);
    CHECK(parse_editor_command(&e, "reopen-closed-file", NULL) == PARSE_NOTFOUND);
    CHECK(!parse_editor_command(&e, "create-file", file));
    CHECK(!parse_editor_paste(&e, "x\r\ny\rz\n"));
    CHECK(parse_buffer_find(parse_editor_view(&e)->buffer, 0, "x\ny\nz\n", 6) == 0);
    CHECK(!parse_editor_command(&e, "undo", NULL));
    CHECK(!parse_editor_insert(&e, "abc\r\nxyz", 8));
    ParseView *opened = parse_editor_view(&e);
    ParseBuffer *original = opened->buffer;
    CHECK(!parse_editor_new(&e, "./parse-create-test.txt") && e.buffers.len == 2);
    CHECK(opened->buffer == original && parse_buffer_dirty(original));
    CHECK(parse_editor_command(&e, "kill-buffer", NULL) == PARSE_CONFLICT);
    CHECK(!parse_editor_command(&e, "save-buffer", NULL));
    opened->cursor = 5;
    CHECK(!parse_editor_command(&e, "kill-buffer", NULL));
    CHECK(parse_editor_command(&e, "create-file", file) == PARSE_CONFLICT && e.buffers.len == 1);
    CHECK(!parse_editor_command(&e, "reopen-closed-file", NULL));
    CHECK(opened->cursor == 5 && parse_buffer_size(opened->buffer) == 8 &&
          parse_buffer_crlf(opened->buffer));
    CHECK(!parse_editor_paste(&e, "a\nb\r\nc\r"));
    CHECK(parse_buffer_find(opened->buffer, 0, "a\r\nb\r\nc\r\n", 9) == 5);
    CHECK(!parse_editor_command(&e, "undo", NULL));
    CHECK(!parse_editor_command(&e, "kill-buffer", NULL));
    CHECK(!remove(file));
    CHECK(parse_editor_command(&e, "reopen-closed-file", NULL) == PARSE_NOTFOUND);
    CHECK(!parse_write_file(file, "a", 1));
    CHECK(!parse_editor_command(&e, "reopen-closed-file", NULL) && opened->cursor == 1);
    remove(file);
    parse_editor_destroy(&e);
    puts("editor tests passed");
    return 0;
}
