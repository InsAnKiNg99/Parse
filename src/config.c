#include "parse/config.h"
#include "parse/platform.h"
#include "tomlc17.h"
#include <limits.h>
#include <string.h>
ParseStatus parse_config_load(ParseEditor *e, const char *path) {
    ParseString s = {0};
    ParseStatus r = parse_read_file(path, &s);
    if (r)
        return r;
    if (s.len > INT_MAX) {
        parse_string_destroy(&s);
        return PARSE_UNSUPPORTED;
    }
    toml_result_t t = toml_parse(s.data, (int)s.len);
    if (!t.ok) {
        parse_editor_message(e, t.errmsg);
        toml_free(t);
        parse_string_destroy(&s);
        return PARSE_INVALID;
    }
    ParseLineNumbers numbers = e->numbers;
    int font = e->font_size;
    bool light = e->light;
    toml_datum_t editor = toml_get(t.toptab, "editor"),
                 appearance = toml_get(t.toptab, "appearance");
    if (editor.type != TOML_UNKNOWN && editor.type != TOML_TABLE)
        r = PARSE_INVALID;
    if (!r && appearance.type != TOML_UNKNOWN && appearance.type != TOML_TABLE)
        r = PARSE_INVALID;
    if (!r && editor.type == TOML_TABLE) {
        toml_datum_t v = toml_get(editor, "line_numbers");
        if (v.type != TOML_UNKNOWN)
            r = v.type == TOML_STRING ? parse_editor_option(e, "line-numbers", v.u.s)
                                      : PARSE_INVALID;
    }
    if (!r && appearance.type == TOML_TABLE) {
        toml_datum_t v = toml_get(appearance, "font_size");
        if (v.type != TOML_UNKNOWN) {
            char value[32];
            if (v.type != TOML_INT64)
                r = PARSE_INVALID;
            else {
                snprintf(value, sizeof value, "%lld", (long long)v.u.int64);
                r = parse_editor_option(e, "font-size", value);
            }
        }
        v = toml_get(appearance, "theme");
        if (!r && v.type != TOML_UNKNOWN)
            r = v.type == TOML_STRING ? parse_editor_option(e, "theme", v.u.s) : PARSE_INVALID;
    }
    if (r) {
        e->numbers = numbers;
        e->font_size = font;
        e->light = light;
    }
    toml_free(t);
    parse_string_destroy(&s);
    return r;
}
ParseStatus parse_config_save(ParseEditor *e, const char *path) {
    if (!path || !*path)
        return PARSE_INVALID;
    char s[256];
    int n =
        snprintf(s, sizeof s,
                 "[editor]\nline_numbers = \"%s\"\n[appearance]\nfont_size = %d\ntheme = \"%s\"\n",
                 e->numbers == PARSE_NUMBERS_OFF        ? "off"
                 : e->numbers == PARSE_NUMBERS_RELATIVE ? "relative"
                                                        : "absolute",
                 e->font_size, e->light ? "light" : "dark");
    if (n < 0 || (size_t)n >= sizeof s)
        return PARSE_INVALID;
    return parse_write_file(path, s, (size_t)n);
}
