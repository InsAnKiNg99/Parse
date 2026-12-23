#ifndef PARSE_DIAGNOSTICS_H
#define PARSE_DIAGNOSTICS_H
#include "parse/editor.h"
/* Output locations are one-based. Initialize the path to zero before first use. */
typedef struct {
    ParseString path;
    size_t line, column;
} ParseLocation;
ParseStatus parse_location_read(const char *text, ParseLocation *out);
/* The caller owns the latest compilation buffer. SIZE_MAX starts a new search. */
ParseStatus parse_diagnostic_visit(ParseEditor *editor, const ParseBuffer *output, size_t *current,
                                   bool previous);
#endif
