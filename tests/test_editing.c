#include "parse/editor.h"
#include "parse/platform.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "Line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
#define CMD(name) CHECK(parse_editor_command(&e, name, NULL) == PARSE_OK)
static bool equal(ParseEditor *e, const char *s) {
    ParseBuffer *b = parse_editor_view(e)->buffer;
    ParseString tmp = {0};
    bool ok = parse_buffer_size(b) == strlen(s) && !parse_buffer_copy(b, 0, strlen(s), &tmp) &&
              (!tmp.len || !memcmp(s, tmp.data, tmp.len));
    parse_string_destroy(&tmp);
    return ok;
}
static bool binding(ParseEditor *e, const char *key, const char *name) {
    bool handled;
    const char *cmd;
    return !parse_editor_key(e, key, &handled, &cmd) && handled &&
           (name ? cmd && !strcmp(cmd, name) : !cmd);
}
int main(void) {
    ParseEditor e;
    CHECK(!parse_editor_init(&e));
    ParseView *v = parse_editor_view(&e);
    CHECK(binding(&e, "C-x", NULL) && binding(&e, "C-s", "save-buffer"));
    CHECK(binding(&e, "C-s", "search") && binding(&e, "C-a", "beginning-of-line"));
    CMD("desktop-keymap");
    CHECK(binding(&e, "C-x", "cut-region") && binding(&e, "C-s", "save-buffer") &&
          binding(&e, "C-a", "select-all"));
    CHECK(binding(&e, "C-h", "replace") && binding(&e, "C-S-h", "replace-all"));
    CHECK(!parse_editor_bind(&e, "C-s", "save-as") && binding(&e, "C-s", "save-as"));
    CMD("emacs-keymap");
    CHECK(binding(&e, "C-s", "save-as"));
    CHECK(binding(&e, "C-=", "zoom-in") && binding(&e, "C--", "zoom-out") &&
          binding(&e, "C-0", "zoom-reset"));
    for (int i = 0; i < 50; i++)
        CMD("zoom-in");
    CHECK(e.font_size == 48);
    for (int i = 0; i < 50; i++)
        CMD("zoom-out");
    CHECK(e.font_size == 8);
    CMD("zoom-reset");
    CHECK(e.font_size == 16);
    const char *src = "café foo\r\nfoo\r\nlast";
    CHECK(!parse_editor_insert(&e, src, strlen(src)));
    CMD("beginning-of-buffer");
    CMD("forward-word");
    CHECK(v->cursor == 5);
    CMD("backward-word");
    CHECK(v->cursor == 0);
    CMD("select-word");
    CMD("upcase-region");
    CHECK(equal(&e, "CAFÉ foo\r\nfoo\r\nlast"));
    CMD("downcase-region");
    CHECK(equal(&e, src));
    CMD("delete-word");
    CHECK(equal(&e, " foo\r\nfoo\r\nlast"));
    CMD("undo");
    CHECK(!parse_editor_command(&e, "goto-line", "2") && v->cursor == 11);
    CHECK(parse_editor_command(&e, "goto-line", "4") == PARSE_INVALID && v->cursor == 11);
    CMD("select-line");
    CMD("indent");
    CHECK(equal(&e, "café foo\r\n    foo\r\nlast"));
    CMD("outdent");
    CHECK(equal(&e, src));
    CMD("select-all");
    CMD("indent");
    CHECK(equal(&e, "    café foo\r\n    foo\r\n    last"));
    CMD("undo");
    CHECK(equal(&e, src));
    CMD("beginning-of-buffer");
    CHECK(!parse_editor_command(&e, "search", "foo") && v->mark == 6);
    CMD("find-next");
    CHECK(v->mark == 11);
    CMD("find-previous");
    CHECK(v->mark == 6);
    CMD("find-previous");
    CHECK(v->mark == 11);
    CHECK(!parse_editor_command(&e, "replace", "foo|bar") && equal(&e, "café foo\r\nbar\r\nlast"));
    CMD("undo");
    CHECK(!parse_editor_command(&e, "replace-all", "foo|世界") &&
          equal(&e, "café 世界\r\n世界\r\nlast"));
    CMD("undo");
    CHECK(equal(&e, src));
    CHECK(!parse_editor_command(&e, "replace-all", "foo|") && equal(&e, "café \r\n\r\nlast"));
    CMD("undo");
    CHECK(equal(&e, src));
    parse_alloc_fail_after(1);
    CHECK(parse_editor_command(&e, "replace-all", "foo|x") == PARSE_NOMEM);
    parse_alloc_fail_after(SIZE_MAX);
    CHECK(equal(&e, src));
    CMD("end-of-buffer");
    CMD("delete-line");
    CHECK(equal(&e, "café foo\r\nfoo"));
    CMD("undo");
    CHECK(!parse_editor_command(&e, "save-buffer", "editing-test.txt"));
    CHECK(!parse_editor_command(&e, "revert-buffer", NULL));
    CMD("move-line-down");
    CHECK(equal(&e, "foo\r\ncafé foo\r\nlast"));
    CMD("move-line-up");
    CHECK(equal(&e, src));
    CMD("select-all");
    CMD("toggle-comment");
    CHECK(equal(&e, "# café foo\r\n# foo\r\n# last"));
    CMD("toggle-comment");
    CHECK(equal(&e, src));
    CMD("cancel");
    CMD("beginning-of-buffer");
    CMD("duplicate-line");
    CHECK(equal(&e, "café foo\r\ncafé foo\r\nfoo\r\nlast"));
    CMD("new-buffer");
    CHECK(!parse_editor_insert(&e, "dirty", 5));
    CMD("save-all");
    CHECK(equal(&e, "dirty") && parse_buffer_dirty(v->buffer));
    CMD("previous-buffer");
    CHECK(!parse_buffer_dirty(v->buffer));
    CHECK(!parse_editor_command(&e, "select-buffer", "2") && equal(&e, "dirty"));
    CMD("split-window-right");
    CMD("split-window-below");
    CMD("other-window");
    CMD("delete-window");
    CHECK(e.view_count == 2 && e.node_count == 3 && e.nodes[0].view == -1);
    CMD("delete-window");
    CHECK(e.view_count == 1 && e.nodes[0].view == 0);
    CHECK(parse_editor_command(&e, "delete-window", NULL) == PARSE_CONFLICT);
    CHECK(!parse_editor_new(&e, NULL));
    const char *lines = "β\r\nA\nβ\r\nC \t";
    CHECK(!parse_editor_insert(&e, lines, strlen(lines)));
    CMD("sort-lines");
    CHECK(equal(&e, "A\r\nC \t\nβ\r\nβ"));
    CMD("undo");
    CHECK(equal(&e, lines));
    CMD("delete-duplicate-lines");
    CHECK(equal(&e, "β\r\nA\nC \t"));
    CMD("undo");
    CMD("delete-trailing-whitespace");
    CHECK(equal(&e, "β\r\nA\nβ\r\nC"));
    CMD("undo");
    v = parse_editor_view(&e);
    v->selecting = true;
    v->mark = 0;
    v->cursor = 6;
    CMD("reverse-lines");
    CHECK(equal(&e, "A\r\nβ\nβ\r\nC \t"));
    CMD("undo");
    CHECK(equal(&e, lines));
    CHECK(!parse_editor_new(&e, NULL));
    CHECK(!parse_editor_insert(&e, "a\n\nb\n", 5));
    CMD("reverse-lines");
    CHECK(equal(&e, "b\n\na\n"));
    CHECK(!parse_editor_new(&e, NULL));
    CHECK(parse_editor_command(&e, "normalize-nfc", NULL) == PARSE_INVALID);
    const char *decomposed = "e\xcc\x81 한국어 👩‍💻";
    CHECK(!parse_editor_insert(&e, decomposed, strlen(decomposed)));
    v = parse_editor_view(&e);
    v->mark = 3;
    v->cursor = 0;
    v->selecting = true;
    CMD("normalize-nfc");
    CHECK(equal(&e, "é 한국어 👩‍💻") && v->mark == 2 && !v->cursor);
    CMD("normalize-nfc");
    CMD("undo");
    CHECK(equal(&e, decomposed));
    CMD("redo");
    CMD("select-all");
    CMD("normalize-nfd");
    CMD("normalize-nfc");
    CHECK(equal(&e, "é 한국어 👩‍💻"));
    const char *modes[] = {"css", "html", "lua"};
    const char *wrapped[] = {"/* a\r\nب */", "<!-- a\r\nب -->", "-- a\r\n-- ب"};
    for (int i = 0; i < 3; i++) {
        CHECK(!parse_editor_new(&e, NULL));
        CHECK(!parse_editor_option(&e, "mode", modes[i]));
        CHECK(!parse_editor_insert(&e, "a\r\nب", 5));
        CMD("select-all");
        CMD("toggle-comment");
        CHECK(equal(&e, wrapped[i]));
        CMD("toggle-comment");
        CHECK(equal(&e, "a\r\nب"));
    }
    CMD("new-buffer");
    CHECK(!parse_editor_insert(&e, "    hi", 6));
    CMD("newline");
    CHECK(equal(&e, "    hi\n    "));
    CMD("undo");
    CHECK(equal(&e, "    hi"));
    CMD("open-line-above");
    CHECK(equal(&e, "    \n    hi") && v->cursor == 4);
    CMD("undo");
    CMD("open-line-below");
    CHECK(equal(&e, "    hi\n    ") && v->cursor == 11);
    CHECK(!parse_editor_insert(&e, "there", 5));
    CMD("beginning-of-buffer");
    CMD("join-lines");
    CHECK(equal(&e, "    hi there"));
    CMD("end-of-buffer");
    CMD("newline-plain");
    CHECK(equal(&e, "    hi there\n"));
    CHECK(!parse_editor_option(&e, "indent-width", "2"));
    CMD("indent");
    CHECK(equal(&e, "    hi there\n  "));
    CMD("outdent");
    CMD("insert-tab");
    CHECK(equal(&e, "    hi there\n\t"));
    CMD("new-buffer");
    CHECK(!parse_editor_insert(&e, "e\xcc\x81", 3));
    CMD("indent");
    CHECK(equal(&e, "e\xcc\x81 "));
    CMD("new-buffer");
    const char *block = "x\r\n日\r\nb\r\nz";
    CHECK(!parse_editor_insert(&e, block, strlen(block)));
    v->cursor = 3;
    v->mark = 11;
    v->selecting = true;
    CMD("move-line-up");
    CHECK(equal(&e, "日\r\nb\r\nx\r\nz") && v->cursor == 0 && v->mark == 8);
    CMD("move-line-down");
    CMD("move-line-down");
    CHECK(equal(&e, "x\r\nz\r\n日\r\nb") && v->cursor == 6 && v->mark == 12);
    CMD("delete-line");
    CHECK(equal(&e, "x\r\nz"));
    CMD("undo");
    CHECK(equal(&e, "x\r\nz\r\n日\r\nb"));
    CMD("new-buffer");
    CHECK(!parse_editor_insert(&e, "a\nb\nc", 5));
    v->mark = 0;
    v->cursor = 4;
    v->selecting = true;
    CMD("duplicate-line");
    CHECK(equal(&e, "a\nb\na\nb\nc") && v->mark == 4 && v->cursor == 8);
    CMD("delete-line");
    CHECK(equal(&e, "a\nb\nc"));
    CMD("new-buffer");
    const char *multi = "Ae\xcc\x81日🌏\nx\n123456";
    CHECK(!parse_editor_insert(&e, multi, strlen(multi)));
    CHECK(!parse_editor_command(&e, "goto-line", "1:4") && v->cursor == 7);
    CMD("next-line");
    CHECK(parse_buffer_column(v->buffer, v->cursor) == 1);
    CMD("next-line");
    CHECK(parse_buffer_column(v->buffer, v->cursor) == 3);
    CHECK(parse_editor_command(&e, "goto-line", "1:6") == PARSE_INVALID);
    CHECK(!parse_editor_command(&e, "goto-line", "1:3"));
    CMD("transpose-chars");
    CHECK(equal(&e, "A日e\xcc\x81🌏\nx\n123456"));
    CMD("undo");
    CHECK(equal(&e, multi));
    CMD("count-words");
    CHECK(strstr(e.message.data, "3 words, 13 graphemes"));
    CMD("select-all");
    CMD("classic-keymap");
    CHECK(!e.desktop && binding(&e, "C-Return", "open-line-below"));
    ParseBuffer *item = NULL, *other = NULL;
    CHECK(!parse_editor_output(&e, &item, "one/code.c", "one", 3));
    CHECK(!parse_editor_command(&e, "switch-buffer", "1"));
    CHECK(!parse_editor_command(&e, "switch-buffer", "code.c") && v->buffer == item);
    CHECK(!parse_editor_output(&e, &other, "two/code.c", "two", 3));
    CHECK(parse_editor_command(&e, "select-buffer", "code.c") == PARSE_CONFLICT &&
          v->buffer == other);
    CHECK(!parse_editor_command(&e, "select-buffer", "one/code.c") && v->buffer == item);
    CHECK(parse_editor_command(&e, "switch-buffer", "absent.txt") == PARSE_NOTFOUND &&
          v->buffer == item);
    parse_editor_destroy(&e);
    remove("editing-test.txt");
    puts("Editing commands passed");
    return 0;
}
