#ifndef PARSE_SCHEME_H
#define PARSE_SCHEME_H
#include "parse/editor.h"
ParseStatus parse_scheme_init(ParseEditor *e);
ParseStatus parse_scheme_eval(ParseEditor *e, const char *expression, ParseString *result);
void parse_scheme_destroy(ParseEditor *e);
#endif
