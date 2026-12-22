#ifndef PARSE_NATIVE_H
#define PARSE_NATIVE_H
#include "parse/editor.h"
typedef struct {
    ParseEditor *editor;
    ParseVector modules;
} ParseNative;
void parse_native_init(ParseNative *native, ParseEditor *e);
ParseStatus parse_native_compile(ParseNative *n, const char *library, const char *tcc_root,
                                 const char *sdk, const char *code, ParseString *error);
void parse_native_destroy(ParseNative *native);
#endif
