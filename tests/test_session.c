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

int main(void) {
    ParseEditor e;
    const char *first = "session one.txt", *second = "session two.txt", *session = "session.test";
    remove(session);
    CHECK(!parse_write_file(first, "a\nb\n", 4));
    CHECK(!parse_write_file(second, "e\xcc\x81z", 4));
    CHECK(!parse_editor_init(&e));
    CHECK(!parse_editor_new(&e, first));
    CHECK(!parse_editor_option(&e, "mode", "go"));
    parse_editor_view(&e)->cursor = 2;
    CHECK(!parse_editor_split(&e, true));
    e.active = 1;
    CHECK(!parse_editor_new(&e, second));
    e.views[1].cursor = 3;
    e.views[1].mark = 0;
    e.views[1].selecting = true;
    CHECK(!parse_editor_split(&e, false));
    CHECK(parse_editor_command(&e, "save-session", first) == PARSE_CONFLICT);
    CHECK(!parse_editor_command(&e, "save-session", session));
    CHECK(!parse_editor_command(&e, "save-session", session));
    parse_editor_destroy(&e);
    CHECK(!parse_editor_init(&e));
    ParseBuffer *scratch = e.views[0].buffer;
    ParseString raw = {0};
    CHECK(!parse_read_file(session, &raw));
    CHECK(!parse_write_file("session.bad", raw.data, raw.len - 1));
    CHECK(parse_editor_command(&e, "restore-session", "session.bad") == PARSE_INVALID);
    CHECK(e.buffers.len == 1 && e.views[0].buffer == scratch);
    remove(second);
    CHECK(parse_editor_command(&e, "restore-session", session) != PARSE_OK);
    CHECK(e.buffers.len == 1 && e.views[0].buffer == scratch);
    CHECK(!parse_write_file(second, "e\xcc\x81z", 4));
    CHECK(!parse_editor_command(&e, "restore-session", session));
    CHECK(e.buffers.len == 3 && e.view_count == 3 && e.node_count == 5 && e.active == 1);
    CHECK(e.nodes[0].vertical && !e.nodes[e.nodes[0].second].vertical);
    CHECK(e.views[0].cursor == 2 && !strcmp(parse_buffer_mode(e.views[0].buffer), "go"));
    CHECK(e.views[1].cursor == 3 && e.views[1].selecting && e.views[1].buffer == e.views[2].buffer);
    CHECK(!parse_editor_command(&e, "restore-session", session) && e.buffers.len == 3);
    CHECK(!parse_editor_insert(&e, "x", 1));
    CHECK(parse_editor_command(&e, "restore-session", session) == PARSE_CONFLICT);
    CHECK(parse_editor_command(&e, "save-session", session) == PARSE_CONFLICT);
    CHECK(e.view_count == 3 && parse_buffer_dirty(parse_editor_view(&e)->buffer));
    parse_editor_destroy(&e);
    parse_string_destroy(&raw);
    remove(first);
    remove(second);
    remove(session);
    remove("session.bad");
    return 0;
}
