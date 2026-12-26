#ifndef PARSE_SYNTAX_H
#define PARSE_SYNTAX_H
#include "parse/editor.h"
typedef struct ParseSyntax ParseSyntax;
typedef struct {
    size_t start, end;
    unsigned style;
} ParseSyntaxSpan;
typedef enum { PARSE_DEFINITION, PARSE_ENCLOSING_DEFINITION, PARSE_SYNTAX_PROBLEM } ParseTarget;
typedef struct {
    size_t start, end;
    const char *type;
    bool missing;
} ParseSyntaxLocation;
/* Output references a node type owned by the grammar. */
ParseStatus parse_syntax_locate(ParseSyntax *s, ParseTarget target, size_t point, bool previous,
                                ParseSyntaxLocation *out);
ParseStatus parse_syntax_register(ParseEditor *e);
/* Borrowed until the next cache request. */
ParseStatus parse_editor_syntax(ParseEditor *e, const ParseBuffer *b, ParseSyntax **out);
void parse_syntax_forget(ParseEditor *e, const ParseBuffer *buffer);
void parse_syntax_cache_destroy(ParseEditor *e);
ParseSyntax *parse_syntax_create(void);
bool parse_syntax_supported(const char *mode);
ParseStatus parse_syntax_enclosing(ParseSyntax *s, size_t at, size_t limit, size_t *start,
                                   size_t *end, ParseString *type);
ParseStatus parse_syntax_spans(ParseSyntax *s, size_t start, size_t end, ParseVector *out);
void parse_syntax_destroy(ParseSyntax *s);
ParseStatus parse_syntax_update(ParseSyntax *s, const ParseBuffer *b);
/* Match a punctuation token to a sibling delimiter. Ignore string contents,
   comments and missing tokens inserted by parser recovery. */
/* Check the last token before a line break. end is exclusive. */
bool parse_syntax_indent(ParseSyntax *s, size_t end);
ParseStatus parse_syntax_bracket(ParseSyntax *s, size_t at, size_t *mate);
ParseStatus parse_syntax_node(ParseSyntax *s, size_t at, size_t *start, size_t *end,
                              ParseString *type);
#endif
