#include "parse/editor.h"
#include "parse/platform.h"
#define PCRE2_CODE_UNIT_WIDTH 8
#include <pcre2.h>
#include <string.h>

typedef struct {
    ParseEditor *editor;
    ParseBuffer *buffer;
    ParseString subject;
    pcre2_code *code;
    pcre2_match_data *match;
    pcre2_match_context *context;
    size_t start, end, steps, origin;
    bool retry;
    uint32_t captured;
    double deadline;
} Scan;

static ParseStatus error(ParseEditor *e, const char *what, int code, size_t pos) {
    PCRE2_UCHAR detail[160];
    char message[240];
    if (pcre2_get_error_message(code, detail, sizeof detail) < 0)
        snprintf((char *)detail, sizeof detail, "PCRE2 error %d", code);
    snprintf(message, sizeof message, "%s at byte %zu: %s", what, pos, (const char *)detail);
    parse_editor_message(e, message);
    return code == PCRE2_ERROR_NOMEMORY ? PARSE_NOMEM : PARSE_INVALID;
}
static bool expired(Scan *s) {
    return (++s->steps % 2048) == 0 && parse_monotonic_seconds() > s->deadline;
}
static int callout(pcre2_callout_block *block, void *data) {
    (void)block;
    return expired(data) ? PCRE2_ERROR_CALLOUT : 0;
}
static void close_scan(Scan *s) {
    pcre2_match_data_free(s->match);
    pcre2_match_context_free(s->context);
    pcre2_code_free(s->code);
    parse_string_destroy(&s->subject);
}
static ParseStatus open_scan(Scan *s, ParseEditor *e, const char *pattern, size_t len) {
    s->editor = e;
    s->buffer = parse_editor_view(e)->buffer;
    if (!len || len > 65536 || !parse_utf8_valid(pattern, len)) {
        parse_editor_message(e, "Enter a valid UTF-8 search pattern of 1 to 65536 bytes");
        return PARSE_INVALID;
    }
    uint32_t options = PCRE2_UTF;
    if (e->search.ignore_case)
        options |= PCRE2_CASELESS;
    if (e->search.regex)
        options |= PCRE2_UCP | PCRE2_MULTILINE | PCRE2_NEVER_BACKSLASH_C | PCRE2_AUTO_CALLOUT;
    else
        options |= PCRE2_LITERAL;
    pcre2_compile_context *settings = pcre2_compile_context_create(NULL);
    if (!settings)
        return PARSE_NOMEM;
    pcre2_set_newline(settings, PCRE2_NEWLINE_ANYCRLF);
    pcre2_set_parens_nest_limit(settings, 128);
    int code;
    PCRE2_SIZE offset;
    s->code = pcre2_compile((PCRE2_SPTR)pattern, len, options, &code, &offset, settings);
    pcre2_compile_context_free(settings);
    if (!s->code)
        return error(e, "Pattern", code, offset);
    s->match = pcre2_match_data_create_from_pattern(s->code, NULL);
    s->context = pcre2_match_context_create(NULL);
    if (!s->match || !s->context)
        return PARSE_NOMEM;
    pcre2_set_match_limit(s->context, 1000000);
    pcre2_set_depth_limit(s->context, 1000);
    pcre2_set_heap_limit(s->context, 8192);
    pcre2_set_callout(s->context, callout, s);
    s->deadline = parse_monotonic_seconds() + 2.0;
    return parse_buffer_copy(s->buffer, 0, parse_buffer_size(s->buffer), &s->subject);
}

/* Each subject is a validated snapshot. All offsets come from UTF-8 boundaries.
   After an empty match try a nonempty alternative there before advancing. */
static ParseStatus next_match(Scan *s, size_t from, bool after_empty) {
    for (;;) {
        if (from > s->subject.len)
            return PARSE_NOTFOUND;
        if (expired(s)) {
            parse_editor_message(s->editor, "Search time limit reached. Try a narrower pattern.");
            return PARSE_UNSUPPORTED;
        }
        uint32_t flags = PCRE2_NO_UTF_CHECK;
        if (after_empty)
            flags |= PCRE2_ANCHORED | PCRE2_NOTEMPTY_ATSTART;
        int rc = pcre2_match(s->code, (PCRE2_SPTR)s->subject.data, s->subject.len, from, flags,
                             s->match, s->context);
        if (rc == PCRE2_ERROR_NOMATCH) {
            if (!after_empty || from == s->subject.len)
                return PARSE_NOTFOUND;
            if (s->subject.data[from] == '\r' && s->subject.data[from + 1] == '\n')
                from++;
            do {
                from++;
            } while (from < s->subject.len && ((unsigned char)s->subject.data[from] & 192) == 128);
            after_empty = false;
            continue;
        }
        if (rc == PCRE2_ERROR_CALLOUT || rc == PCRE2_ERROR_MATCHLIMIT ||
            rc == PCRE2_ERROR_DEPTHLIMIT || rc == PCRE2_ERROR_HEAPLIMIT) {
            parse_editor_message(s->editor, "Regex exceeded search limits. Simplify the pattern.");
            return PARSE_UNSUPPORTED;
        }
        if (rc < 0)
            return error(s->editor, "Match", rc, from);
        /* Replay the original match for Replace One, including \K and anchored retries. */
        s->captured = (uint32_t)rc;
        s->origin = from;
        s->retry = after_empty;
        PCRE2_SIZE *pair = pcre2_get_ovector_pointer(s->match);
        s->start = pair[0];
        s->end = pair[1];
        if (s->start < from || s->end < s->start || s->end > s->subject.len ||
            (after_empty && s->end == from)) {
            parse_editor_message(s->editor, "Pattern returned an invalid match range");
            return PARSE_INVALID;
        }
        return PARSE_OK;
    }
}

static bool same_query(ParseEditor *e, const char *p, size_t len) {
    return e->query.len == len && len && !memcmp(e->query.data, p, len);
}
static ParseStatus remember(ParseEditor *e, const char *p, size_t len) {
    if (same_query(e, p, len))
        return PARSE_OK;
    ParseString q = {0};
    ParseStatus r = parse_string_set(&q, p, len);
    if (r)
        return r;
    ParseString *history = e->search.previous;
    size_t slot = 0;
    while (slot < PARSE_QUERY_HISTORY - 2 && history[slot].len &&
           (history[slot].len != len || memcmp(history[slot].data, p, len)))
        slot++;
    parse_string_destroy(&history[slot]);
    memmove(history + 1, history, slot * sizeof *history);
    history[0] = e->query;
    e->query = q;
    e->search.buffer_id = 0;
    return PARSE_OK;
}
static bool current_hit(ParseEditor *e, const char *p, size_t n) {
    ParseSearch *last = &e->search;
    ParseView *v = parse_editor_view(e);
    return v->selecting && last->buffer_id == parse_buffer_id(v->buffer) &&
           last->revision == parse_buffer_revision(v->buffer) && last->cursor == v->cursor &&
           last->mark == v->mark && last->last_regex == last->regex &&
           last->last_ignore_case == last->ignore_case && same_query(e, p, n);
}
static void select_hit(ParseEditor *e, const Scan *s) {
    size_t start = s->start, end = s->end;
    ParseView *v = parse_editor_view(e);
    ParseSearch *last = &e->search;
    v->mark = parse_buffer_snap(v->buffer, start, false);
    v->cursor = start == end ? v->mark : parse_buffer_snap(v->buffer, end, true);
    v->selecting = true;
    last->origin = s->origin;
    last->retry = s->retry;
    last->start = start;
    last->end = end;
    last->mark = v->mark;
    last->cursor = v->cursor;
    last->buffer_id = parse_buffer_id(v->buffer);
    last->revision = parse_buffer_revision(v->buffer);
    last->last_regex = last->regex;
    last->last_ignore_case = last->ignore_case;
}
static ParseStatus backwards(Scan *s, size_t before, bool exclude_empty) {
    size_t from = 0, previous = SIZE_MAX, previous_end = 0;
    bool retry = false, wrapped = false, previous_retry = false;
    size_t previous_origin = 0;
    for (;;) {
        ParseStatus r = next_match(s, from, retry);
        if (r == PARSE_NOTFOUND)
            break;
        if (r)
            return r;
        if (s->end > before || (exclude_empty && s->start == before)) {
            if (!wrapped && previous != SIZE_MAX)
                break;
            wrapped = true;
        }
        previous_retry = s->retry;
        previous_origin = s->origin;
        previous = s->start;
        previous_end = from = s->end;
        retry = s->start == s->end;
    }
    if (previous == SIZE_MAX)
        return PARSE_NOTFOUND;
    s->retry = previous_retry;
    s->origin = previous_origin;
    s->start = previous;
    s->end = previous_end;
    return PARSE_OK;
}
static ParseStatus find(ParseEditor *e, const char *arg, bool reverse) {
    const char *pattern = arg && *arg ? arg : e->query.data;
    size_t len = pattern ? strlen(pattern) : 0;
    if (!len || len > 65536 || !parse_utf8_valid(pattern, len)) {
        parse_editor_message(e, "Enter a valid UTF-8 search pattern of 1 to 65536 bytes");
        return PARSE_INVALID;
    }
    ParseView *v = parse_editor_view(e);
    ParseSearch *last = &e->search;
    bool current = current_hit(e, pattern, len);
    size_t from = current ? last->end : v->cursor;
    bool empty = current && last->start == last->end;
    Scan s = {0};
    ParseStatus r = PARSE_OK;
    if (!reverse && !last->regex && !last->ignore_case) {
        /* Keep basic literal navigation allocation-free on repeat. */
        s.origin = from;
        s.start = parse_buffer_find(v->buffer, from, pattern, len);
        if (s.start == SIZE_MAX && from) {
            s.origin = 0;
            s.start = parse_buffer_find(v->buffer, 0, pattern, len);
        }
        if (s.start == SIZE_MAX)
            r = PARSE_NOTFOUND;
        else
            s.end = s.start + len;
    } else {
        r = open_scan(&s, e, pattern, len);
        if (!r && reverse) {
            size_t before = current                               ? last->start
                            : v->selecting && v->mark < v->cursor ? v->mark
                                                                  : v->cursor;
            r = backwards(&s, before, empty);
        } else if (!r) {
            r = next_match(&s, from, empty);
            if (r == PARSE_NOTFOUND && (from || empty))
                r = next_match(&s, 0, false);
        }
    }
    if (!r || r == PARSE_NOTFOUND) {
        ParseStatus saved = remember(e, pattern, len);
        if (saved)
            r = saved;
    }
    if (!r) {
        select_hit(e, &s);
        parse_editor_message(e, last->regex ? "Regex match" : "Match");
    }
    close_scan(&s);
    return r;
}

static ParseStatus budget_error(ParseEditor *e) {
    parse_editor_message(e, "Replacement exceeds the 16 MiB undo budget. No edits made.");
    return PARSE_UNSUPPORTED;
}
/* Parse the template once and expand directly from the match offsets. This keeps
   replacement semantics independent of the PCRE2 substitute API version. */
typedef struct {
    const char *text; /* NULL means a capture. Other spans borrow the template or constants. */
    size_t length;
    uint32_t group;
} Part;

static bool digit(char c) { return c >= '0' && c <= '9'; }

static ParseStatus parse_template(Scan *s, const char *with, ParseVector *parts) {
    const char *p = with;
    const uint32_t groups = pcre2_get_ovector_count(s->match);
    while (*p) {
        const char *begin = p;
        Part part = {0};
        if (!s->editor->search.regex || (*p != '$' && *p != '\\')) {
            part.text = p;
            part.length = s->editor->search.regex ? strcspn(p, "$\\") : strlen(p);
            p += part.length;
        } else if (*p == '\\' && !digit(p[1])) {
            p++;
            switch (*p) {
            case '\\':
            case '$':
                part.text = p;
                break;
            case 'n':
                part.text = "\n";
                break;
            case 'r':
                part.text = "\r";
                break;
            case 't':
                part.text = "\t";
                break;
            default:
                return error(s->editor, "Replacement", PCRE2_ERROR_BADREPLACEMENT,
                             (size_t)(begin - with));
            }
            part.length = 1;
            p++;
        } else if (*p == '$' && p[1] == '$') {
            part.text = "$";
            part.length = 1;
            p += 2;
        } else {
            p++;
            bool braces = *p == '{';
            if (braces)
                p++;
            if (digit(*p)) {
                do {
                    uint32_t d = (uint32_t)(*p++ - '0');
                    if (part.group > (UINT32_MAX - d) / 10)
                        return error(s->editor, "Replacement", PCRE2_ERROR_NOSUBSTRING,
                                     (size_t)(begin - with));
                    part.group = part.group * 10 + d;
                } while (digit(*p));
            } else if (braces) {
                const char *end = strchr(p, '}');
                if (!end || end == p)
                    return error(s->editor, "Replacement", PCRE2_ERROR_BADREPLACEMENT,
                                 (size_t)(begin - with));
                ParseString name = {0};
                ParseStatus r = parse_string_set(&name, p, (size_t)(end - p));
                if (r)
                    return r;
                int group = pcre2_substring_number_from_name(s->code, (PCRE2_SPTR)name.data);
                parse_string_destroy(&name);
                if (group < 0)
                    return error(s->editor, "Replacement", group, (size_t)(begin - with));
                part.group = (uint32_t)group;
                p = end;
            } else if (*p == '&') {
                p++;
            } else
                return error(s->editor, "Replacement", PCRE2_ERROR_BADREPLACEMENT,
                             (size_t)(begin - with));
            if (braces) {
                if (*p != '}')
                    return error(s->editor, "Replacement", PCRE2_ERROR_BADREPLACEMENT,
                                 (size_t)(begin - with));
                p++;
            }
            if (part.group >= groups)
                return error(s->editor, "Replacement", PCRE2_ERROR_NOSUBSTRING,
                             (size_t)(begin - with));
        }
        if (parts->len >= 65536) {
            parse_editor_message(s->editor, "Too many replacement fragments");
            return PARSE_UNSUPPORTED;
        }
        ParseStatus r = parse_vector_push(parts, &part);
        if (r)
            return r;
    }
    return PARSE_OK;
}
static ParseStatus expand(Scan *s, ParseString *out, ParseVector *parts, size_t limit) {
    PCRE2_SIZE *offsets = pcre2_get_ovector_pointer(s->match);
    for (size_t i = 0; i < parts->len; i++) {
        const Part *part = parse_vector_at(parts, i);
        const char *text = part->text;
        size_t n = part->length;
        if (!text) {
            if (part->group >= s->captured)
                continue;
            size_t a = offsets[2 * part->group], z = offsets[2 * part->group + 1];
            if (a == PCRE2_UNSET)
                continue;
            if (a > z || z > s->subject.len) {
                parse_editor_message(s->editor, "Invalid capture range");
                return PARSE_INVALID;
            }
            text = s->subject.data + a;
            n = z - a;
        }
        if (n > limit)
            return budget_error(s->editor);
        ParseStatus r = parse_string_append(out, text, n);
        if (r)
            return r;
        limit -= n;
    }
    return PARSE_OK;
}
static ParseStatus transform(ParseEditor *e, const char *pattern, size_t len, const char *with,
                             bool all, bool count_only) {
    if (!pattern || !len || !with || !parse_utf8_valid(with, strlen(with)))
        return PARSE_INVALID;
    ParseView *v = parse_editor_view(e);
    ParseBuffer *b = v->buffer;
    if (!count_only && parse_buffer_generated(b)) {
        parse_editor_message(e, "Read-only buffer");
        return PARSE_UNSUPPORTED;
    }
    Scan s = {0};
    ParseString output = {0};
    ParseStatus r = open_scan(&s, e, pattern, len);
    ParseVector parts;
    parse_vector_init(&parts, sizeof(Part));
    if (!r && !count_only)
        r = parse_template(&s, with, &parts);
    size_t first = 0, end = 0, count = 0;
    bool hit = current_hit(e, pattern, len);
    size_t from = all                                   ? 0
                  : hit                                 ? e->search.origin
                  : v->selecting && v->mark < v->cursor ? v->mark
                                                        : v->cursor;
    bool retry = !all && hit && e->search.retry;
    while (!r) {
        r = next_match(&s, from, retry);
        if (!all && r == PARSE_NOTFOUND && from)
            r = next_match(&s, 0, false);
        if (r == PARSE_NOTFOUND) {
            if (count || count_only)
                r = PARSE_OK;
            break;
        }
        if (r)
            break;
        if (!all && hit && (s.start != e->search.start || s.end != e->search.end)) {
            parse_editor_message(e, "Selection is no longer a match");
            r = PARSE_INVALID;
            break;
        }
        if (!count)
            first = end = s.start;
        if (!count_only) {
            size_t removed = s.end - first, gap = s.start - end;
            if (removed > PARSE_HISTORY_LIMIT || output.len > PARSE_HISTORY_LIMIT - removed ||
                gap > PARSE_HISTORY_LIMIT - removed - output.len) {
                r = budget_error(e);
                break;
            }
            r = parse_string_append(&output, s.subject.data + end, gap);
            if (!r)
                r = expand(&s, &output, &parts, PARSE_HISTORY_LIMIT - removed - output.len);
            if (r)
                break;
        }
        count++;
        from = end = s.end;
        retry = s.start == s.end;
        if (!all)
            break;
    }
    if (!r || r == PARSE_NOTFOUND) {
        ParseStatus saved = remember(e, pattern, len);
        if (saved)
            r = saved;
    }
    if (!r && !count_only) {
        if (end - first != output.len || memcmp(s.subject.data + first, output.data, output.len))
            r = parse_editor_replace(e, first, end - first, output.data, output.len);
        if (!r) {
            v->cursor = parse_buffer_snap(b, first + output.len, true);
            v->selecting = false;
            e->search.buffer_id = 0;
        }
    }
    if (!r) {
        char msg[96];
        snprintf(msg, sizeof msg, "%s %zu match%s", count_only ? "Found" : "Replaced", count,
                 count == 1 ? "" : "es");
        parse_editor_message(e, msg);
    }
    parse_vector_destroy(&parts);
    parse_string_destroy(&output);
    close_scan(&s);
    return r;
}
ParseStatus parse_replace_matches(ParseEditor *e, const char *pattern, size_t len, const char *with,
                                  bool all) {
    return transform(e, pattern, len, with, all, false);
}

const char *parse_search_mode(ParseEditor *e, const char *cmd) {
    if (!strcmp(cmd, "search-regex") || !strcmp(cmd, "replace-regex") ||
        !strcmp(cmd, "replace-regex-all"))
        e->search.regex = true;
    else if (!strcmp(cmd, "search-ignore-case") || !strcmp(cmd, "replace-ignore-case") ||
             !strcmp(cmd, "replace-ignore-case-all"))
        e->search.ignore_case = true;
    else if (!strcmp(cmd, "search-literal"))
        e->search.regex = false;
    else
        return cmd;
    if (!strncmp(cmd, "search-", 7))
        return "search";
    return strstr(cmd, "-all") ? "replace-all" : "replace";
}
static ParseStatus command(ParseEditor *e, const char *arg) {
    const char *cmd = parse_search_mode(e, e->active_command);
    if (!strcmp(cmd, "toggle-regex") || !strcmp(cmd, "toggle-case-fold")) {
        bool *setting = !strcmp(cmd, "toggle-regex") ? &e->search.regex : &e->search.ignore_case;
        *setting = !*setting;
        char msg[96];
        snprintf(msg, sizeof msg, "%s search, %s", e->search.regex ? "Regex" : "Literal",
                 e->search.ignore_case ? "ignore case" : "match case");
        parse_editor_message(e, msg);
        return PARSE_OK;
    }
    if (!strcmp(cmd, "count-matches")) {
        if (!arg || !*arg)
            arg = e->query.data;
        return arg ? transform(e, arg, strlen(arg), "", true, true) : PARSE_INVALID;
    }
    if (!strcmp(cmd, "replace") || !strcmp(cmd, "replace-all")) {
        const char *sep = arg ? strchr(arg, '|') : NULL;
        if (!sep || sep == arg) {
            parse_editor_message(e, "Use pattern|replacement or open the two separate prompts");
            return PARSE_INVALID;
        }
        return parse_replace_matches(e, arg, (size_t)(sep - arg), sep + 1,
                                     !strcmp(cmd, "replace-all"));
    }
    return find(e, arg, !strcmp(cmd, "find-previous"));
}
static const ParseCommand commands[] = {
    {"search", "Search using current regex and case settings", command},
    {"find-next", "Repeat the last search forward", command},
    {"find-previous", "Repeat the last search backward", command},
    {"replace", "Replace one match (find|replacement)", command},
    {"replace-all", "Replace all matches (find|replacement)", command},
    {"toggle-regex", "Toggle regular expressions for search and replacement", command},
    {"toggle-case-fold", "Toggle case-insensitive matching", command},
    {"search-regex", "Enable regex and search", command},
    {"search-literal", "Disable regex and search", command},
    {"search-ignore-case", "Ignore case and search", command},
    {"replace-regex", "Enable regex and replace one match", command},
    {"replace-regex-all", "Enable regex and replace all matches", command},
    {"replace-ignore-case", "Ignore case and replace one match", command},
    {"replace-ignore-case-all", "Ignore case and replace all matches", command},
    {"count-matches", "Count non-overlapping matches in this document", command}};
ParseStatus parse_search_register(ParseEditor *e) {
    for (size_t i = 0; i < sizeof commands / sizeof *commands; i++) {
        ParseStatus r = parse_editor_register(e, &commands[i]);
        if (r)
            return r;
    }
    return PARSE_OK;
}
