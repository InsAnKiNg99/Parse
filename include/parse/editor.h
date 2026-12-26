#ifndef PARSE_EDITOR_H
#define PARSE_EDITOR_H
#include "parse/buffer.h"
#include "parse/theme.h"
#define PARSE_MAX_VIEWS 16
#define PARSE_MAX_NODES (2 * PARSE_MAX_VIEWS - 1)
typedef enum { PARSE_NUMBERS_OFF, PARSE_NUMBERS_ABSOLUTE, PARSE_NUMBERS_RELATIVE } ParseLineNumbers;
typedef struct {
    ParseBuffer *buffer;
    size_t cursor, mark, top_line, left_byte;
    bool selecting;
    size_t goal_column, goal_point;
    uint64_t goal_revision;
    bool goal_set;
} ParseView;
typedef struct {
    int first, second, view;
    bool vertical;
} ParseLayout;
extern const char *const parse_color_names[PARSE_COLOR_COUNT];
typedef struct ParseEditor ParseEditor;
enum { PARSE_QUERY_HISTORY = 16 };
typedef struct {
    bool regex, ignore_case;
    ParseString previous[PARSE_QUERY_HISTORY - 1];
    /* Remember the exact match separately from the grapheme-safe UI selection. */
    uint64_t buffer_id, revision;
    size_t start, end, cursor, mark, origin;
    bool retry;
    bool last_regex, last_ignore_case;
} ParseSearch;
typedef ParseStatus (*ParseCommandFn)(ParseEditor *, const char *);
typedef struct {
    const char *name, *doc;
    ParseCommandFn fn;
} ParseCommand;
typedef struct {
    ParseString sequence, command, mode;
    const char *desktop_command;
} ParseBinding;
struct ParseEditor {
    ParseVector buffers, commands, bindings;
    ParseView views[PARSE_MAX_VIEWS];
    ParseLayout nodes[PARSE_MAX_NODES];
    int view_count, node_count, active;
    ParseLineNumbers numbers;
    int font_size, indent_width;
    bool auto_indent;
    /* Zero inherits the theme. Other values store RGB plus one. */
    uint32_t colors[PARSE_COLOR_COUNT];
    size_t theme;
    bool quit_requested, desktop;
    ParseString query, last_closed;
    size_t closed_point;
    ParseSearch search;
    ParseString message, pending_keys, portable_settings, after_save;
    ParseVector hooks;
    bool running_after_save;
    struct ParseSyntaxCache *syntax_cache;
    void *scheme;
    void *user_data;
    void *native_runtime;
    const char *active_command;
};
ParseStatus parse_session_register(ParseEditor *e);
ParseStatus parse_search_register(ParseEditor *e);
const char *parse_search_mode(ParseEditor *e, const char *command);
ParseStatus parse_replace_matches(ParseEditor *e, const char *find, size_t len, const char *with,
                                  bool all);
ParseStatus parse_editing_register(ParseEditor *e);
const char *parse_binding_command(const ParseEditor *e, const ParseBinding *binding);
ParseStatus parse_editor_init(ParseEditor *e);
void parse_editor_destroy(ParseEditor *e);
ParseView *parse_editor_view(ParseEditor *e);
ParseStatus parse_editor_new(ParseEditor *e, const char *path);
/* Reuse an editor-owned, read-only output buffer across process runs. */
ParseStatus parse_editor_output(ParseEditor *e, ParseBuffer **slot, const char *name,
                                const char *text, size_t len);
ParseStatus parse_editor_switch(ParseEditor *e, size_t index);
ParseStatus parse_editor_split(ParseEditor *e, bool vertical);
ParseStatus parse_editor_close_view(ParseEditor *e);
ParseStatus parse_editor_replace(ParseEditor *e, size_t at, size_t len, const char *s, size_t n);
ParseStatus parse_editor_paste(ParseEditor *e, const char *text);
ParseStatus parse_editor_insert(ParseEditor *e, const char *text, size_t n);
ParseStatus parse_editor_type(ParseEditor *e, const char *text, size_t n, bool join);
ParseStatus parse_editor_delete(ParseEditor *e, bool backward);
void parse_editor_move(ParseEditor *e, int direction);
void parse_editor_line_move(ParseEditor *e, int delta);
ParseStatus parse_editor_command(ParseEditor *e, const char *name, const char *arg);
ParseStatus parse_editor_register(ParseEditor *e, const ParseCommand *command);
ParseStatus parse_editor_bind(ParseEditor *e, const char *sequence, const char *command);
ParseStatus parse_editor_bind_mode(ParseEditor *e, const char *mode, const char *sequence,
                                   const char *command);
ParseStatus parse_editor_key(ParseEditor *e, const char *key, bool *handled, const char **command);
ParseStatus parse_editor_option(ParseEditor *e, const char *name, const char *value);
ParseStatus parse_editor_get_option(const ParseEditor *e, const char *name, ParseString *out);
ParseStatus parse_editor_hook(ParseEditor *e, const char *event, const char *command, bool add);
ParseStatus parse_editor_after_save(ParseEditor *e, const char *command);
void parse_editor_message(ParseEditor *e, const char *message);
#endif
