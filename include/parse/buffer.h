#ifndef PARSE_BUFFER_H
#define PARSE_BUFFER_H
#include "parse/foundation.h"
enum { PARSE_HISTORY_LIMIT = 16 * 1024 * 1024 };
typedef struct ParseBuffer ParseBuffer;
/* Caller-owned tracking positions. Release even after closing or replacing the buffer. */
typedef struct ParseMarker ParseMarker;
ParseMarker *parse_marker_create(ParseBuffer *b, size_t at, bool advance);
void parse_marker_destroy(ParseMarker *m);
size_t parse_marker_position(const ParseMarker *m);
void parse_buffer_remember_point(ParseBuffer *b, size_t at);
size_t parse_buffer_point(const ParseBuffer *b);
ParseBuffer *parse_buffer_create(void);
void parse_buffer_destroy(ParseBuffer *b);
ParseStatus parse_buffer_open(ParseBuffer *b, const char *path);
ParseStatus parse_buffer_save(ParseBuffer *b, const char *path);
ParseStatus parse_buffer_generate(ParseBuffer *b, const char *name, const char *text, size_t len);
bool parse_buffer_generated(const ParseBuffer *b);
const char *parse_buffer_name(const ParseBuffer *b);
/* A manual mode overrides filename detection until reset to "auto". */
const char *parse_buffer_mode(const ParseBuffer *b);
bool parse_mode_valid(const char *mode);
ParseStatus parse_buffer_set_mode(ParseBuffer *b, const char *mode);
const char *parse_buffer_path(const ParseBuffer *b);
size_t parse_buffer_size(const ParseBuffer *b);
bool parse_buffer_dirty(const ParseBuffer *b);
uint64_t parse_buffer_id(const ParseBuffer *b);
uint64_t parse_buffer_revision(const ParseBuffer *b);
ParseStatus parse_buffer_check_disk(const ParseBuffer *b);
bool parse_buffer_crlf(const ParseBuffer *b);
char parse_buffer_byte(const ParseBuffer *b, size_t at);
ParseStatus parse_buffer_copy(const ParseBuffer *b, size_t at, size_t len, ParseString *out);
ParseStatus parse_buffer_replace(ParseBuffer *b, size_t at, size_t len, const char *text,
                                 size_t text_len);
/* A typing run may merge adjacent inserts, never crossing a save point. */
ParseStatus parse_buffer_type(ParseBuffer *b, size_t at, const char *text, size_t n, bool join);
typedef struct {
    size_t at, removed, inserted;
} ParseChange;
ParseStatus parse_buffer_history_step(ParseBuffer *b, bool redo, ParseChange *change);
ParseStatus parse_buffer_undo(ParseBuffer *b, size_t *cursor);
ParseStatus parse_buffer_redo(ParseBuffer *b, size_t *cursor);
size_t parse_buffer_line_count(const ParseBuffer *b);
size_t parse_buffer_line_at(const ParseBuffer *b, size_t pos);
size_t parse_buffer_line_start(const ParseBuffer *b, size_t line);
size_t parse_buffer_line_end(const ParseBuffer *b, size_t line);
size_t parse_buffer_next(const ParseBuffer *b, size_t pos);
size_t parse_buffer_prev(const ParseBuffer *b, size_t pos);
/* Clamp a byte offset to an extended grapheme boundary in the chosen direction. */
size_t parse_buffer_snap(const ParseBuffer *b, size_t byte, bool forward);
size_t parse_buffer_find(const ParseBuffer *b, size_t start, const char *needle, size_t n);
/* Zero-based visual editing units, independent of the UTF-8 byte width. */
size_t parse_buffer_column(const ParseBuffer *b, size_t pos);
size_t parse_utf8_last_cluster(const char *text, size_t len);
bool parse_utf8_valid(const char *text, size_t len);
#endif
