#include "parse/config.h"
#include "parse/platform.h"
#include "tomlc17.h"
#include <limits.h>
#include <string.h>
static bool valid_string(toml_datum_t value) {
    return value.type == TOML_STRING && (size_t)value.u.str.len == strlen(value.u.s);
}
ParseStatus parse_config_load(ParseEditor *e, const char *path) {
    ParseString s = {0};
    ParseStatus r = parse_read_file(path, &s);
    if (r)
        return r;
    if (s.len > INT_MAX) {
        parse_string_destroy(&s);
        return PARSE_UNSUPPORTED;
    }
    if (!parse_utf8_valid(s.data, s.len)) {
        parse_string_destroy(&s);
        return PARSE_INVALID;
    }
    toml_result_t t = toml_parse(s.data, (int)s.len);
    if (!t.ok) {
        parse_editor_message(e, t.errmsg);
        toml_free(t);
        parse_string_destroy(&s);
        return PARSE_INVALID;
    }
    ParseLineNumbers numbers = e->numbers;
    int font = e->font_size, indent = e->indent_width;
    bool automatic = e->auto_indent;
    size_t theme = e->theme;
    bool desktop = e->desktop;
    bool regex = e->search.regex, ignore_case = e->search.ignore_case;
    uint32_t colors[PARSE_COLOR_COUNT];
    memcpy(colors, e->colors, sizeof colors);
    toml_datum_t palette = toml_get(t.toptab, "colors");
    if (palette.type != TOML_UNKNOWN && palette.type != TOML_TABLE)
        r = PARSE_INVALID;
    for (int i = 0; !r && palette.type == TOML_TABLE && i < PARSE_COLOR_COUNT; i++) {
        toml_datum_t v = toml_get(palette, parse_color_names[i]);
        if (v.type == TOML_UNKNOWN)
            continue;
        char option[40];
        snprintf(option, sizeof option, "color-%s", parse_color_names[i]);
        r = valid_string(v) ? parse_editor_option(e, option, v.u.s) : PARSE_INVALID;
    }
    toml_datum_t editor = toml_get(t.toptab, "editor"),
                 appearance = toml_get(t.toptab, "appearance");
    if (editor.type != TOML_UNKNOWN && editor.type != TOML_TABLE)
        r = PARSE_INVALID;
    if (!r && appearance.type != TOML_UNKNOWN && appearance.type != TOML_TABLE)
        r = PARSE_INVALID;
    if (!r && editor.type == TOML_TABLE) {
        toml_datum_t map = toml_get(editor, "keymap");
        if (map.type != TOML_UNKNOWN)
            r = valid_string(map) ? parse_editor_option(e, "keymap", map.u.s) : PARSE_INVALID;
        toml_datum_t v = toml_get(editor, "line_numbers");
        if (!r && v.type != TOML_UNKNOWN)
            r = valid_string(v) ? parse_editor_option(e, "line-numbers", v.u.s) : PARSE_INVALID;
        v = toml_get(editor, "indent_width");
        if (v.type == TOML_INT64 && v.u.int64 >= 1 && v.u.int64 <= 8)
            e->indent_width = (int)v.u.int64;
        else if (v.type != TOML_UNKNOWN)
            r = PARSE_INVALID;
        v = toml_get(editor, "auto_indent");
        if (v.type == TOML_BOOLEAN)
            e->auto_indent = v.u.boolean;
        else if (v.type != TOML_UNKNOWN)
            r = PARSE_INVALID;
        v = toml_get(editor, "search_regex");
        if (v.type == TOML_BOOLEAN)
            e->search.regex = v.u.boolean;
        else if (v.type != TOML_UNKNOWN)
            r = PARSE_INVALID;
        v = toml_get(editor, "case_fold_search");
        if (v.type == TOML_BOOLEAN)
            e->search.ignore_case = v.u.boolean;
        else if (v.type != TOML_UNKNOWN)
            r = PARSE_INVALID;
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
            r = valid_string(v) ? parse_editor_option(e, "theme", v.u.s) : PARSE_INVALID;
    }
    if (r) {
        e->numbers = numbers;
        e->font_size = font;
        e->indent_width = indent;
        e->auto_indent = automatic;
        e->desktop = desktop;
        e->search.regex = regex;
        e->search.ignore_case = ignore_case;
        e->theme = theme;
        memcpy(e->colors, colors, sizeof colors);
    }
    toml_free(t);
    parse_string_destroy(&s);
    return r;
}
ParseStatus parse_config_save(ParseEditor *e, const char *path) {
    if (!path || !*path)
        path = e->portable_settings.data;
    if (!path || !*path)
        return PARSE_INVALID;
    char s[768];
    int n = snprintf(
        s, sizeof s,
        "[editor]\nkeymap = \"%s\"\nline_numbers = \"%s\"\nsearch_regex = "
        "%s\ncase_fold_search = %s\nindent_width = %d\nauto_indent = %s\n[appearance]\nfont_size = "
        "%d\ntheme = \"%s\"\n",
        e->desktop ? "desktop" : "classic",
        e->numbers == PARSE_NUMBERS_OFF        ? "off"
        : e->numbers == PARSE_NUMBERS_RELATIVE ? "relative"
                                               : "absolute",
        e->search.regex ? "true" : "false", e->search.ignore_case ? "true" : "false",
        e->indent_width, e->auto_indent ? "true" : "false", e->font_size,
        parse_themes[e->theme].name);
    if (n < 0 || (size_t)n >= sizeof s)
        return PARSE_INVALID;
    size_t len = (size_t)n;
    bool header = true;
    for (int i = 0; i < PARSE_COLOR_COUNT; i++) {
        if (!e->colors[i])
            continue;
        n = snprintf(s + len, sizeof s - len, "%s%s = \"#%06x\"\n", header ? "[colors]\n" : "",
                     parse_color_names[i], (unsigned)(e->colors[i] - 1));
        if (n < 0 || (size_t)n >= sizeof s - len)
            return PARSE_INVALID;
        len += (size_t)n;
        header = false;
    }
    return parse_write_file(path, s, len);
}

ParseStatus parse_config_portable(ParseEditor *e, const char *base) {
    if (!base || !*base)
        return PARSE_INVALID;
    ParseString path = {0};
    size_t n = strlen(base);
    ParseStatus r = parse_string_set(&path, base, n);
    if (!r && base[n - 1] != '/' && base[n - 1] != '\\')
        r = parse_string_append(&path, "/", 1);
    if (!r)
        r = parse_string_append(&path, "parse.toml", 10);
    if (!r)
        r = parse_config_load(e, path.data);
    if (r && r != PARSE_NOTFOUND) {
        parse_string_destroy(&path);
        return r;
    }
    parse_string_destroy(&e->portable_settings);
    e->portable_settings = path;
    return PARSE_OK;
}
