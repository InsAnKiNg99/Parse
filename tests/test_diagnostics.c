#include "parse/diagnostics.h"
#include "parse/platform.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "Failed line %d: %s\n", __LINE__, #x);                                 \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
static int compiler_output(const char *log, const char *file) {
    ParseString text = {0};
    CHECK(parse_read_file(log, &text) == PARSE_OK);
    ParseEditor editor;
    CHECK(parse_editor_init(&editor) == PARSE_OK);
    ParseBuffer *out = parse_editor_view(&editor)->buffer;
    CHECK(!parse_buffer_generate(out, "*compilation*", text.data, text.len));
    size_t current = SIZE_MAX;
    CHECK(!parse_diagnostic_visit(&editor, out, &current, false));
    ParseView *v = parse_editor_view(&editor);
    CHECK(!strcmp(parse_buffer_path(v->buffer), file));
    CHECK(parse_buffer_line_at(v->buffer, v->cursor) == 1);
    parse_editor_destroy(&editor);
    parse_string_destroy(&text);
    return 0;
}
int main(int argc, char **argv) {
    if (argc == 3)
        return compiler_output(argv[1], argv[2]);
    ParseLocation loc = {0};
    CHECK(!parse_location_read("C:\\src dir\\file.c:12:4: error", &loc));
    CHECK(!strcmp(loc.path.data, "C:\\src dir\\file.c") && loc.line == 12 && loc.column == 4);
    CHECK(!parse_location_read("C:\\src\\f.c(22,9): error C1", &loc));
    CHECK(loc.line == 22 && loc.column == 9);
    CHECK(!parse_location_read("foo.c:3: warning", &loc) && loc.column == 1);
    CHECK(parse_location_read("file:184467440737095516160: warning", &loc) == PARSE_NOTFOUND);
    CHECK(parse_location_read("file:0: error", &loc) == PARSE_NOTFOUND);
    parse_string_destroy(&loc.path);
    ParseEditor e;
    CHECK(!parse_editor_init(&e));
    const char *file = "parse diagnostics.c", *source = "one\n\xc3\xa9x\n";
    CHECK(!parse_write_file(file, source, strlen(source)));
    ParseBuffer *b = parse_editor_view(&e)->buffer;
    const char *text = "build\nmissing-source-test:5: warn\nparse diagnostics.c:2:2: error\nparse "
                       "diagnostics.c(1,3) : warning\n";
    CHECK(!parse_buffer_generate(b, "*compilation*", text, strlen(text)));
    size_t index = SIZE_MAX;
    CHECK(!parse_diagnostic_visit(&e, b, &index, false) && index == 2);
    CHECK(parse_editor_view(&e)->cursor == 6);
    CHECK(!parse_editor_insert(&e, "!", 1));
    CHECK(!parse_diagnostic_visit(&e, b, &index, false) && index == 3);
    CHECK(parse_editor_view(&e)->cursor == 2 && parse_buffer_dirty(parse_editor_view(&e)->buffer));
    CHECK(!parse_diagnostic_visit(&e, b, &index, true) && index == 2);
    CHECK(!parse_diagnostic_visit(&e, b, &index, true) && index == 3 && e.buffers.len == 2);
    parse_editor_destroy(&e);
    remove(file);
    return 0;
}
