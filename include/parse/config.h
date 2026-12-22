#ifndef PARSE_CONFIG_H
#define PARSE_CONFIG_H
#include "parse/editor.h"
ParseStatus parse_config_load(ParseEditor *e, const char *path);
ParseStatus parse_config_save(ParseEditor *e, const char *path);
/* Use the executable directory, never the directory of the opened file. */
ParseStatus parse_config_portable(ParseEditor *e, const char *base);
#endif
