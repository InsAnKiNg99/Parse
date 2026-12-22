#ifndef PARSE_SYNTAX_H
#define PARSE_SYNTAX_H
#include "parse/buffer.h"
typedef struct ParseSyntax ParseSyntax;
typedef struct {
    size_t start, end;
    unsigned style;
} ParseSyntaxSpan;
ParseSyntax *parse_syntax_create(void);
ParseStatus parse_syntax_spans(ParseSyntax *s, size_t start, size_t end, ParseVector *out);
void parse_syntax_destroy(ParseSyntax *s);
ParseStatus parse_syntax_update(ParseSyntax *s, const ParseBuffer *b);
ParseStatus parse_syntax_node(ParseSyntax *s, size_t at, size_t *start, size_t *end,
                              ParseString *type);
#endif
