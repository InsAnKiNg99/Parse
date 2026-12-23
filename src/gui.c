#include "parse/gui.h"
#include "parse/config.h"
#include "parse/diagnostics.h"
#include "parse/native.h"
#include "parse/package.h"
#include "parse/platform.h"
#include "parse/services.h"
#include "parse_icon.h"
#ifdef PARSE_HAVE_SYNTAX
#include "parse/syntax.h"
#endif
#ifdef PARSE_HAVE_SCHEME
#include "parse/scheme.h"
#endif
#include <SDL3/SDL.h>
#ifdef PARSE_HAVE_TTF
#include "text_render.h"
#endif
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    PROMPT_NONE,
    PROMPT_COMMAND,
    PROMPT_OPEN,
    PROMPT_SAVE,
    PROMPT_SEARCH,
    PROMPT_EVAL,
    PROMPT_FUNCTION,
    PROMPT_VARIABLE,
    PROMPT_QUIT
} Prompt;
typedef struct {
    ParseEditor *e;
    SDL_Window *window;
    SDL_Renderer *renderer;
    Prompt prompt;
    ParseJob job;
    bool package_job, showing_source;
    ParseBuffer *packages;
    uint64_t preview_id;
    ParseNative native;
    ParseDirectory directory;
    ParseBuffer *settings, *compilation;
    size_t diagnostic_line;
#ifdef PARSE_HAVE_SYNTAX
    ParseSyntax *syntax;
#endif
    ParseString input, preedit;
    size_t preedit_start, preedit_end;
    Uint64 typed_at;
    int candidate;
    float char_w, row_h;
    int scale, font_size;
    SDL_FRect rects[PARSE_MAX_VIEWS];
    bool follow, redraw, captured, verify_frame, frame_ok;
    char suppress[16];
#ifdef PARSE_HAVE_TTF
    TextRenderer text;
#endif
} Gui;
static SDL_Color col(Gui *g, int which) {
    static const SDL_Color dark[] = {
        {23, 26, 32, 255},    {31, 36, 43, 255}, {218, 225, 235, 255}, {124, 139, 160, 255},
        {104, 166, 220, 255}, {54, 72, 97, 255}, {236, 174, 112, 255}, {156, 203, 154, 255}};
    static const SDL_Color light[] = {
        {248, 249, 251, 255}, {233, 237, 242, 255}, {37, 42, 49, 255},  {100, 111, 127, 255},
        {27, 85, 151, 255},   {194, 215, 242, 255}, {149, 61, 21, 255}, {31, 118, 75, 255}};
    if (g->e->colors[which]) {
        uint32_t rgb = g->e->colors[which] - 1u;
        return (SDL_Color){(Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255};
    }
    return g->e->light ? light[which] : dark[which];
}
static void color(Gui *g, SDL_Color c) { SDL_SetRenderDrawColor(g->renderer, c.r, c.g, c.b, c.a); }
static void fill(Gui *g, SDL_FRect r, int c) {
    color(g, col(g, c));
    SDL_RenderFillRect(g->renderer, &r);
}
static float width(Gui *g, const char *s, size_t n) {
#ifdef PARSE_HAVE_TTF
    if (g->text.primary) {
        return text_width(&g->text, s, n);
    }
#endif
    (void)s;
    return (float)n * g->char_w;
}
static float position(Gui *g, const char *s, size_t len, size_t offset) {
#ifdef PARSE_HAVE_TTF
    if (g->text.primary)
        return text_position(&g->text, s, len, offset);
#endif
    (void)len;
    return width(g, s, offset);
}
static void label(Gui *g, float x, float y, const char *s, int c) {
    if (!s || !*s)
        return;
#ifdef PARSE_HAVE_TTF
    if (g->text.primary) {
        if (text_draw(&g->text, s, col(g, c), x, y))
            return;
        /* Surface path for renderers that cannot create an atlas. */
        SDL_Surface *surface = TTF_RenderText_Blended(g->text.primary, s, 0, col(g, c));
        if (surface) {
            SDL_Texture *t = SDL_CreateTextureFromSurface(g->renderer, surface);
            if (t) {
                SDL_FRect r = {x, y, (float)surface->w, (float)surface->h};
                SDL_RenderTexture(g->renderer, t, NULL, &r);
                SDL_DestroyTexture(t);
            }
            SDL_DestroySurface(surface);
        }
        return;
    }
#endif
    color(g, col(g, c));
    SDL_RenderDebugText(g->renderer, x, y + 2, s);
}
static void font_refresh(Gui *g) {
    if (g->font_size == g->e->font_size)
        return;
    g->font_size = g->e->font_size;
#ifdef PARSE_HAVE_TTF
    if (g->text.primary) {
        text_reset(&g->text, g->renderer, (float)g->font_size);
        g->row_h = (float)TTF_GetFontHeight(g->text.primary) + 5;
        int w = 8, h = 0;
        TTF_GetStringSize(g->text.primary, "M", 1, &w, &h);
        g->char_w = (float)w;
        g->scale = 1;
        SDL_SetRenderScale(g->renderer, 1, 1);
        return;
    }
#endif
    g->scale = g->font_size >= 24 ? 3 : g->font_size >= 16 ? 2 : 1;
    g->char_w = 8;
    g->row_h = 14;
    SDL_SetRenderScale(g->renderer, (float)g->scale, (float)g->scale);
}
static const char *basename_parse(const char *path) {
    const char *name = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\')
            name = p + 1;
    return *name ? name : "*scratch*";
}
static void safe_display(ParseString *s) {
    for (size_t i = 0; i < s->len; i++)
        if (s->data[i] == '\t')
            s->data[i] = ' ';
}
static size_t min_size(size_t a, size_t b) { return a < b ? a : b; }
static size_t text_offset(const ParseString *s, size_t at, Sint32 count) {
    if (count < 0)
        return s->len;
    while (count-- && at < s->len) {
        ++at;
        while (at < s->len && ((unsigned char)s->data[at] & 0xc0u) == 0x80u)
            ++at;
    }
    return at;
}
/* Preedit belongs to the input method. Only committed text changes a document. */
static void caret(Gui *g, float x, float y) {
    float scale = (float)g->scale;
    SDL_Rect area = {(int)(x * scale), (int)(y * scale), 2, (int)(g->row_h * scale)};
    if (g->preedit.len) {
        float w = width(g, g->preedit.data, g->preedit.len);
        fill(g, (SDL_FRect){x, y, w + 2, g->row_h}, 1);
        float first = position(g, g->preedit.data, g->preedit.len, g->preedit_start);
        float last = position(g, g->preedit.data, g->preedit.len, g->preedit_end);
        if (last != first)
            fill(g, (SDL_FRect){x + SDL_min(first, last), y, SDL_fabsf(last - first), g->row_h}, 5);
        label(g, x, y, g->preedit.data, 2);
        fill(g, (SDL_FRect){x, y + g->row_h - 2, w, 1}, 4);
        x += first;
        area.x = (int)(x * scale);
    }
    SDL_SetTextInputArea(g->window, &area, 0);
    fill(g, (SDL_FRect){x, y + 1, 1.5f, g->row_h - 2}, 4);
}
/* Avoid clipping a combining sequence or emoji at the viewport edge. */
static size_t line_origin(ParseBuffer *b, size_t start, size_t end, size_t skip) {
    size_t at = start + min_size(skip, end - start);
    return skip ? min_size(end, parse_buffer_snap(b, at, true)) : start;
}
static void follow_column(Gui *g, ParseView *v, size_t line, float available) {
    ParseBuffer *b = v->buffer;
    size_t start = parse_buffer_line_start(b, line);
    size_t cursor = min_size(v->cursor, parse_buffer_line_end(b, line));
    size_t col = cursor - start;
    if (col < v->left_byte || col - v->left_byte > 4096) {
        size_t context = available > 0 ? (size_t)(available / (2 * g->char_w)) : 0;
        v->left_byte = col - min_size(col, min_size(context, 4096));
    }
    size_t at = line_origin(b, start, cursor, v->left_byte);
    ParseString s = {0};
    if (parse_buffer_copy(b, at, cursor - at, &s))
        return;
    safe_display(&s);
    size_t cut = 0;
    float limit = available - g->char_w;
    /* Recenter in chunks instead of shifting the entire line on each keystroke. */
    while (cut < s.len && width(g, s.data + cut, s.len - cut) > limit) {
        size_t step = (s.len - cut) / 4 + 1;
        cut = line_origin(b, at + cut, cursor, step) - at;
    }
    v->left_byte = at - start + cut;
    parse_string_destroy(&s);
}
/* Drawing and hit testing must use the same clipped run and origin. */
static bool visible_line(Gui *g, ParseView *v, SDL_FRect r, size_t line, size_t *at, size_t end,
                         ParseString *s, float *x) {
    ParseBuffer *b = v->buffer;
    *at = line_origin(b, *at, end, v->left_byte);
    size_t budget = (size_t)(r.w / g->char_w + 8) * 4;
    if (line == parse_buffer_line_at(b, v->cursor) && v->cursor >= *at && v->cursor - *at > budget)
        budget = v->cursor - *at;
    size_t visible = min_size(end - *at, min_size(budget, 8192));
    if (visible && *at + visible < end) {
        size_t boundary = parse_buffer_snap(b, *at + visible, false);
        visible = boundary > *at ? boundary - *at : 0;
    }
    if (parse_buffer_copy(b, *at, visible, s))
        return false;
    safe_display(s);
#ifdef PARSE_HAVE_TTF
    TextRun *run = text_run(&g->text, s->data, s->len);
    if (run && run->rtl)
        *x = r.x + r.w - 3 - (float)run->width;
#else
    (void)x;
#endif
    return true;
}

static size_t hit_test(Gui *g, ParseView *v, size_t at, const ParseString *s, float local) {
    /* Compare measured positions at grapheme boundaries, including zero-width joins. */
    size_t low = 0, high = s->len;
    float left = position(g, s->data, s->len, 0), right = position(g, s->data, s->len, s->len);
    bool rtl = left > right;
    while (low < high) {
        size_t mid = parse_buffer_snap(v->buffer, at + low + (high - low) / 2, false) - at;
        if (mid <= low)
            mid = parse_buffer_next(v->buffer, at + low) - at;
        if (mid >= high)
            break;
        float x = position(g, s->data, s->len, mid);
        if (rtl ? x > local : x < local) {
            low = mid;
            left = x;
        } else {
            high = mid;
            right = x;
        }
    }
    return at + (SDL_fabsf(local - left) <= SDL_fabsf(local - right) ? low : high);
}
static void draw_view(Gui *g, int idx, SDL_FRect r) {
    ParseEditor *e = g->e;
    ParseView *v = &e->views[idx];
    ParseBuffer *b = v->buffer;
    g->rects[idx] = r;
    fill(g, r, 0);
    float gutter = e->numbers == PARSE_NUMBERS_OFF ? 8 : 7 * g->char_w;
    float body = r.h - g->row_h;
    size_t rows = body > 0 ? (size_t)(body / g->row_h) : 0;
    if (!rows)
        return;
    size_t line = parse_buffer_line_at(b, v->cursor);
    follow_column(g, v, line, r.w - gutter);
    if (idx == e->active && g->follow) {
        if (line < v->top_line)
            v->top_line = line;
        if (line >= v->top_line + rows)
            v->top_line = line - rows + 1;
    }
    if (v->top_line >= parse_buffer_line_count(b))
        v->top_line = parse_buffer_line_count(b) - 1;
#ifdef PARSE_HAVE_SYNTAX
    bool colored = !strcmp(parse_buffer_mode(b), "c");
    if (colored) {
        if (!g->syntax)
            g->syntax = parse_syntax_create();
        colored = g->syntax && parse_syntax_update(g->syntax, b) == PARSE_OK;
    }
    ParseVector spans;
    parse_vector_init(&spans, sizeof(ParseSyntaxSpan));
#endif
    SDL_Rect clip = {(int)r.x, (int)r.y, (int)r.w, (int)body};
    SDL_SetRenderClipRect(g->renderer, &clip);
    for (size_t k = 0; k < rows; k++) {
        size_t l = v->top_line + k;
        if (l >= parse_buffer_line_count(b))
            break;
        float y = r.y + (float)k * g->row_h;
        size_t at = parse_buffer_line_start(b, l), end = parse_buffer_line_end(b, l);
        if (l == line)
            fill(g, (SDL_FRect){r.x, y, r.w, g->row_h}, 1);
        if (e->numbers != PARSE_NUMBERS_OFF) {
            char n[32];
            size_t number = e->numbers == PARSE_NUMBERS_RELATIVE && l != line
                                ? (l > line ? l - line : line - l)
                                : l + 1;
            snprintf(n, sizeof n, "%5zu", number);
            label(g, r.x + 2, y, n, l == line ? 4 : 3);
        }
        ParseString s = {0};
        float x = r.x + gutter;
        if (visible_line(g, v, r, l, &at, end, &s, &x)) {
            SDL_Rect text_clip = {(int)(r.x + gutter), (int)y, (int)SDL_max(0.0f, r.w - gutter),
                                  (int)g->row_h};
            SDL_SetRenderClipRect(g->renderer, &text_clip);
            size_t a = v->mark < v->cursor ? v->mark : v->cursor,
                   z = v->mark > v->cursor ? v->mark : v->cursor;
            if (v->selecting && z > at && a <= end) {
                size_t from = a > at ? min_size(a - at, s.len) : 0, to = min_size(z - at, s.len);
                float first = position(g, s.data, s.len, from),
                      last = position(g, s.data, s.len, to);
                float left = SDL_min(first, last), right = SDL_max(first, last);
                fill(g,
                     (SDL_FRect){x + left, y, right - left + ((z > end) ? g->char_w : 0), g->row_h},
                     5);
            }
            label(g, x, y, s.data, 2);
#ifdef PARSE_HAVE_SYNTAX
            if (colored && !parse_syntax_spans(g->syntax, at, at + s.len, &spans)) {
                for (size_t k2 = 0; k2 < spans.len; k2++) {
                    ParseSyntaxSpan *span = parse_vector_at(&spans, k2);
                    size_t left = span->start - at, right = span->end - at;
                    if (right <= s.len && left < right) {
                        char saved = s.data[right];
                        s.data[right] = 0;
                        label(g, x + width(g, s.data, left), y, s.data + left, (int)span->style);
                        s.data[right] = saved;
                    }
                }
            }
#endif

            if (idx == e->active && l == line) {
                float cx = x + position(g, s.data, s.len, min_size(v->cursor - at, s.len));
                if (g->prompt == PROMPT_NONE)
                    caret(g, cx, y);
            }
            SDL_SetRenderClipRect(g->renderer, &clip);
        }
        parse_string_destroy(&s);
    }
#ifdef PARSE_HAVE_SYNTAX
    parse_vector_destroy(&spans);
#endif
    SDL_SetRenderClipRect(g->renderer, NULL);
    float status_y = r.y + r.h - g->row_h;
    fill(g, (SDL_FRect){r.x, status_y, r.w, g->row_h}, idx == e->active ? 5 : 1);
    char status[512];
    snprintf(status, sizeof status, " %s%s   %zu:%zu   %s  UTF-8",
             parse_buffer_dirty(b) ? "* " : "", basename_parse(parse_buffer_name(b)), line + 1,
             parse_buffer_column(b, v->cursor) + 1, parse_buffer_mode(b));
    SDL_Rect status_clip = {(int)r.x, (int)status_y, (int)r.w, (int)g->row_h};
    SDL_SetRenderClipRect(g->renderer, &status_clip);
    label(g, r.x + 2, status_y, status, 2);
    SDL_SetRenderClipRect(g->renderer, NULL);
    color(g, col(g, 3));
    SDL_RenderLine(g->renderer, r.x + r.w - 1, r.y, r.x + r.w - 1, r.y + r.h);
}
static void layout(Gui *g, int node, SDL_FRect r) {
    ParseLayout *n = &g->e->nodes[node];
    if (n->view >= 0) {
        draw_view(g, n->view, r);
        return;
    }
    SDL_FRect a = r, b = r;
    if (n->vertical) {
        a.w = r.w / 2;
        b.x += a.w;
        b.w -= a.w;
    } else {
        a.h = r.h / 2;
        b.y += a.h;
        b.h -= a.h;
    }
    layout(g, n->first, a);
    layout(g, n->second, b);
}
static const char *extra[] = {"execute-command",
                              "describe-function",
                              "describe-variable",
                              "set-variable",
                              "eval-expression",
                              "copy-region",
                              "paste",
                              "save-as",
                              "open-directory",
                              "directory-refresh",
                              "directory-parent",
                              "compile-buffer",
                              "compile-trusted-extension",
                              "run-command",
                              "compile-project",
                              "next-error",
                              "previous-error",
                              "eval-buffer",
                              "run-buffer",
                              "cancel-process",
                              "directory-create",
                              "directory-delete-confirmed",
                              "directory-copy",
                              "directory-move",
                              "directory-rename",
                              "directory-new-file",
                              "customize",
                              "save-settings",
                              "package-plan",
#ifdef PARSE_HAVE_PACKAGE_TOOL
                              "package-install",
                              "package-remove",
                              "package-show",
                              "package-activate",
                              "package-list",
                              "package-update",
                              "package-rollback",
#endif
                              "syntax-node-at",
                              "select-syntax-node"};
static bool matches(const char *name, const char *text) {
    if (!text || !*text)
        return true;
    while (*text && *name) {
        if (tolower((unsigned char)*text) == tolower((unsigned char)*name))
            text++;
        name++;
    }
    return !*text;
}
static size_t candidates(Gui *g, const char **out, size_t cap) {
    size_t n = 0;
    const char *filter = g->input.data ? g->input.data : "";
    if (!cap || strchr(filter, ' '))
        return 0;
    const size_t registered = g->e->commands.len;
    for (size_t i = 0; i < registered + sizeof extra / sizeof *extra; i++) {
        const char *name = i < registered
                               ? ((ParseCommand *)parse_vector_at(&g->e->commands, i))->name
                               : extra[i - registered];
        /* Keep looking for an exact match even after the visible list fills. */
        if (*filter && !strcmp(name, filter)) {
            out[0] = name;
            return 1;
        }
        if (n < cap && matches(name, filter))
            out[n++] = name;
        if (n == cap && !*filter)
            break;
    }
    return n;
}
static const char *prompt_name(Prompt p) {
    switch (p) {
    case PROMPT_COMMAND:
        return "M-x ";
    case PROMPT_OPEN:
        return "Find file: ";
    case PROMPT_SAVE:
        return "Save as: ";
    case PROMPT_SEARCH:
        return "Search: ";
    case PROMPT_EVAL:
        return "Eval Scheme: ";
    case PROMPT_FUNCTION:
        return "Describe function: ";
    case PROMPT_VARIABLE:
        return "Variable: ";
    case PROMPT_QUIT:
        return "Unsaved changes. Type yes to discard: ";
    default:
        return "";
    }
}
static void draw(Gui *g) {
    font_refresh(g);
    int w, h;
    if (!SDL_GetRenderOutputSize(g->renderer, &w, &h) || w <= 0 || h <= 0) {
        g->redraw = false;
        return;
    }
    float fw = (float)w / (float)g->scale, fh = (float)h / (float)g->scale;
    const char *items[6];
    size_t n = g->prompt == PROMPT_COMMAND ? candidates(g, items, 6) : 0;
    float mini = g->row_h * (float)(1 + n);
    color(g, col(g, 0));
    SDL_RenderClear(g->renderer);
    layout(g, 0, (SDL_FRect){0, 0, fw, fh - mini});
    fill(g, (SDL_FRect){0, fh - mini, fw, mini}, 1);
    if (g->prompt != PROMPT_NONE) {
        const char *p = prompt_name(g->prompt);
        label(g, 4, fh - mini, p, 4);
        float x = 4 + width(g, p, strlen(p));
        label(g, x, fh - mini, g->input.data, 2);
        caret(g, x + position(g, g->input.data, g->input.len, g->input.len), fh - mini);
        for (size_t i = 0; i < n; i++) {
            float y = fh - mini + (float)(i + 1) * g->row_h;
            if ((int)i == g->candidate)
                fill(g, (SDL_FRect){0, y, fw, g->row_h}, 5);
            label(g, 8, y, items[i], 2);
        }
    } else
        label(g, 4, fh - mini,
              g->e->pending_keys.len ? g->e->pending_keys.data : g->e->message.data, 3);
    const char *capture = getenv("PARSE_SMOKE_SCREENSHOT");
    if (!g->captured && (g->verify_frame || (capture && *capture))) {
        g->captured = true;
        SDL_Surface *shot = SDL_RenderReadPixels(g->renderer, NULL);
        if (shot) {
            /* A uniform frame may indicate a driver that initialized but failed to draw. */
            if (g->verify_frame && shot->w > 0 && shot->h > 1 && SDL_LockSurface(shot)) {
                const unsigned char *pixels = shot->pixels;
                size_t bytes = (size_t)shot->w * SDL_BYTESPERPIXEL(shot->format);
                if (bytes && shot->pitch > 0 && bytes <= (size_t)shot->pitch) {
                    for (int row = 1; row < shot->h; row++) {
                        if (memcmp(pixels, pixels + (size_t)row * (size_t)shot->pitch, bytes)) {
                            g->frame_ok = true;
                            break;
                        }
                    }
                }
                SDL_UnlockSurface(shot);
            }
            if (capture && *capture && !SDL_SaveBMP(shot, capture))
                g->frame_ok = false;
            SDL_DestroySurface(shot);
        }
    }
    SDL_RenderPresent(g->renderer);
    g->follow = false;
    g->redraw = false;
}
static void begin_prompt(Gui *g, Prompt p) {
    g->prompt = p;
    g->candidate = 0;
    parse_string_destroy(&g->input);
    g->redraw = true;
}
static void report(Gui *g, ParseStatus r, const char *ok) {
    if (r)
        parse_editor_message(g->e, parse_status_string(r));
    else if (ok)
        parse_editor_message(g->e, ok);
    g->redraw = true;
    g->follow = true;
}
static ParseStatus refresh_settings(Gui *g, size_t line) {
    ParseEditor *e = g->e;
    char text[640];
    int n = snprintf(text, sizeof text,
                     "Parse settings\n\n"
                     "  Line numbers       < %s >\n"
                     "  Font size          < %d >\n"
                     "  Theme              < %s >\n\n"
                     "Up/Down selects a row. Left/Right or Enter changes it.\n"
                     "M-x set-variable color-accent #58a6ff\n"
                     "%s\n",
                     e->numbers == PARSE_NUMBERS_OFF        ? "off"
                     : e->numbers == PARSE_NUMBERS_RELATIVE ? "relative"
                                                            : "absolute",
                     e->font_size, e->light ? "light" : "dark",
                     e->portable_settings.data ? "M-x save-settings saves beside Parse."
                                               : "M-x save-settings PATH writes your changes.");
    if (n < 0 || (size_t)n >= sizeof text)
        return PARSE_INVALID;
    size_t rows[PARSE_MAX_VIEWS] = {0};
    for (int i = 0; i < e->view_count; ++i) {
        ParseView *v = &e->views[i];
        if (v->buffer == g->settings)
            rows[i] = parse_buffer_line_at(v->buffer, v->cursor);
    }
    ParseStatus r = parse_editor_output(e, &g->settings, "*customize*", text, (size_t)n);
    if (r)
        return r;
    rows[e->active] = line;
    for (int i = 0; i < e->view_count; ++i) {
        ParseView *v = &e->views[i];
        if (v->buffer == g->settings)
            v->cursor = v->mark = parse_buffer_line_start(v->buffer, rows[i]);
    }
    return PARSE_OK;
}
static bool settings_key(Gui *g, SDL_Keycode keycode) {
    ParseView *v = parse_editor_view(g->e);
    if (!g->settings || v->buffer != g->settings)
        return false;
    size_t line = parse_buffer_line_at(v->buffer, v->cursor);
    if (line < 2 || line > 4)
        line = 2;
    if (keycode == SDLK_UP || keycode == SDLK_DOWN) {
        line = 2 + (line - 2 + (keycode == SDLK_UP ? 2 : 1)) % 3;
        v->cursor = v->mark = parse_buffer_line_start(v->buffer, line);
        v->selecting = false;
        report(g, PARSE_OK, NULL);
        return true;
    }
    if (keycode != SDLK_LEFT && keycode != SDLK_RIGHT && keycode != SDLK_RETURN &&
        keycode != SDLK_KP_ENTER)
        return false;
    int step = keycode == SDLK_LEFT ? -1 : 1;
    ParseEditor *e = g->e;
    ParseLineNumbers old_numbers = e->numbers;
    int old_font = e->font_size;
    bool old_theme = e->light;
    if (line == 2)
        e->numbers = (ParseLineNumbers)(((int)e->numbers + step + 3) % 3);
    else if (line == 3) {
        int size = e->font_size + step;
        if (size >= 8 && size <= 48)
            e->font_size = size;
    } else
        e->light = !e->light;
    ParseStatus status = refresh_settings(g, line);
    if (status) {
        e->numbers = old_numbers;
        e->font_size = old_font;
        e->light = old_theme;
    }
    report(g, status, "Changed for this session. M-x save-settings to keep changes");
    return true;
}
static void run(Gui *g, const char *cmd, const char *arg) {
    if (!cmd)
        return;
    if (!strcmp(cmd, "execute-command")) {
        begin_prompt(g, PROMPT_COMMAND);
        return;
    }
    if (!strcmp(cmd, "find-file") && (!arg || !*arg)) {
        begin_prompt(g, PROMPT_OPEN);
        return;
    }
    if ((!strcmp(cmd, "save-buffer") && (!arg || !*arg) &&
         !*parse_buffer_path(parse_editor_view(g->e)->buffer)) ||
        (!strcmp(cmd, "save-as") && (!arg || !*arg))) {
        begin_prompt(g, PROMPT_SAVE);
        return;
    }
    if (!strcmp(cmd, "save-as"))
        cmd = "save-buffer";
    if (!strcmp(cmd, "search") && (!arg || !*arg)) {
        begin_prompt(g, PROMPT_SEARCH);
        return;
    }
    if (!strcmp(cmd, "eval-expression") && (!arg || !*arg)) {
        begin_prompt(g, PROMPT_EVAL);
        return;
    }
    if (!strcmp(cmd, "describe-function") && (!arg || !*arg)) {
        begin_prompt(g, PROMPT_FUNCTION);
        return;
    }
    if (!strcmp(cmd, "describe-variable") && (!arg || !*arg)) {
        begin_prompt(g, PROMPT_VARIABLE);
        return;
    }
    if (!strcmp(cmd, "set-variable") && arg) {
        const char *space = strchr(arg, ' ');
        if (space) {
            ParseString key = {0};
            if (!parse_string_append(&key, arg, (size_t)(space - arg)))
                report(g, parse_editor_option(g->e, key.data, space + 1), "Variable set");
            parse_string_destroy(&key);
            return;
        }
        report(g, PARSE_INVALID, NULL);
        return;
    }
    if (!strcmp(cmd, "copy-region")) {
        ParseView *v = parse_editor_view(g->e);
        size_t a = v->mark < v->cursor ? v->mark : v->cursor,
               z = v->mark > v->cursor ? v->mark : v->cursor;
        ParseString s = {0};
        if (v->selecting && parse_buffer_copy(v->buffer, a, z - a, &s) == PARSE_OK) {
            SDL_SetClipboardText(s.data);
            parse_editor_message(g->e, "Copied");
        }
        parse_string_destroy(&s);
        return;
    }
    if (!strcmp(cmd, "paste")) {
        char *s = SDL_GetClipboardText();
        if (s) {
            report(g, parse_editor_insert(g->e, s, strlen(s)), NULL);
            SDL_free(s);
        }
        return;
    }
    if (!strcmp(cmd, "eval-expression")) {
#ifdef PARSE_HAVE_SCHEME
        ParseString s = {0};
        ParseStatus r = parse_scheme_eval(g->e, arg, &s);
        parse_editor_message(g->e, s.data ? s.data : parse_status_string(r));
        parse_string_destroy(&s);
#else
        report(g, PARSE_UNSUPPORTED, NULL);
#endif
        return;
    }
    if (!strcmp(cmd, "describe-function")) {
        for (size_t i = 0; i < g->e->commands.len; i++) {
            ParseCommand *c = parse_vector_at(&g->e->commands, i);
            if (!strcmp(c->name, arg)) {
                parse_editor_message(g->e, c->doc);
                return;
            }
        }
        report(g, PARSE_NOTFOUND, NULL);
        return;
    }
    if (!strcmp(cmd, "describe-variable")) {
        ParseString value = {0};
        ParseStatus r = parse_editor_get_option(g->e, arg, &value);
        if (!r) {
            char description[128];
            snprintf(description, sizeof description, "%s: %s", arg, value.data);
            parse_editor_message(g->e, description);
        }
        report(g, r, NULL);
        parse_string_destroy(&value);
        return;
    }
#ifdef PARSE_HAVE_PACKAGE_TOOL
    bool named = !strcmp(cmd, "package-install") || !strcmp(cmd, "package-remove") ||
                 !strcmp(cmd, "package-show");
    if (named || !strcmp(cmd, "package-list") || !strcmp(cmd, "package-update") ||
        !strcmp(cmd, "package-rollback")) {
        if (named ? (!arg || !*arg) : (arg && *arg)) {
            report(g, PARSE_INVALID, NULL);
            return;
        }
        const char *base = SDL_GetBasePath();
#ifdef _WIN32
        const char *helper = "parse-pkg.exe";
#else
        const char *helper = "parse-pkg";
#endif
        char path[4096];
        int n = base ? snprintf(path, sizeof path, "%s%s", base, helper) : -1;
        SDL_PathInfo helper_info;
        if (n <= 0 || (size_t)n >= sizeof path || !SDL_GetPathInfo(path, &helper_info)) {
            parse_editor_message(g->e,
                                 "Package helper unavailable. Install parse-pkg beside Parse.");
            return;
        }
        const char *args[] = {path, cmd + strlen("package-"), named ? arg : NULL, NULL};
        ParseStatus result = parse_job_start(&g->job, args);
        if (!result) {
            g->package_job = true;
            g->showing_source = !strcmp(cmd, "package-show");
            g->preview_id = 0;
        }
        report(g, result, "Package command started");
        return;
    }
#endif
    if (!strcmp(cmd, "package-plan")) {
        const char *bar = arg ? strchr(arg, '|') : NULL;
        if (!bar) {
            parse_editor_message(g->e, "Use INDEX.toml|PACKAGE");
            return;
        }
        ParseString path = {0}, plan = {0};
        ParseStatus r = parse_string_append(&path, arg, (size_t)(bar - arg));
        if (!r)
            r = parse_package_plan(path.data, bar + 1, &plan);
        if (!r)
            r = parse_editor_new(g->e, NULL);
        if (!r)
            r = parse_buffer_generate(parse_editor_view(g->e)->buffer, "*package-plan*", plan.data,
                                      plan.len);
        parse_string_destroy(&path);
        parse_string_destroy(&plan);
        report(g, r, "Plan only — packages not installed");
        return;
    }
    if (!strcmp(cmd, "save-settings")) {
        report(g, parse_config_save(g->e, arg), "Settings saved");
        return;
    }
    if (!strcmp(cmd, "customize")) {
        report(g, refresh_settings(g, 2),
               "Use Up/Down to select a setting, Left/Right to change it");
        return;
    }
    if (!strcmp(cmd, "directory-copy") || !strcmp(cmd, "directory-move") ||
        !strcmp(cmd, "directory-rename")) {
        const char *bar = arg ? strchr(arg, '|') : NULL;
        if (!bar || !bar[1]) {
            parse_editor_message(g->e, "Use SOURCE|DESTINATION");
            return;
        }
        ParseString source = {0};
        ParseStatus r = parse_string_append(&source, arg, (size_t)(bar - arg));
        if (!r)
            r = !strcmp(cmd, "directory-copy") ? parse_directory_copy(source.data, bar + 1)
                                               : parse_move_exclusive(source.data, bar + 1);
        parse_string_destroy(&source);
        report(g, r, "Operation completed");
        return;
    }
    if (!strcmp(cmd, "directory-new-file")) {
        ParseStatus r = parse_copy_exclusive(NULL, arg);
        report(g, r, "File created");
        return;
    }
    if (!strcmp(cmd, "directory-refresh") || !strcmp(cmd, "directory-parent")) {
        if (!g->directory.buffer) {
            parse_editor_message(g->e, "Open a directory first");
            return;
        }
        ParseString path = {0};
        ParseStatus r = parse_string_set(&path, g->directory.path.data, g->directory.path.len);
        if (!r && !strcmp(cmd, "directory-parent"))
            r = parse_string_append(&path, "/..", 3);
        if (!r)
            r = parse_directory_open(&g->directory, g->e, path.data);
        parse_string_destroy(&path);
        report(g, r, NULL);
        return;
    }
    if (!strcmp(cmd, "open-directory")) {
        report(g, parse_directory_open(&g->directory, g->e, arg && *arg ? arg : "."), NULL);
        return;
    }
    if (!strcmp(cmd, "directory-create")) {
        report(g, arg && *arg && SDL_CreateDirectory(arg) ? PARSE_OK : PARSE_IO,
               "Directory created");
        return;
    }
    if (!strcmp(cmd, "directory-delete-confirmed")) { /* Explicitly named nonrecursive deletion. */
        report(g,
               arg && !strncmp(arg, "yes|", 4) && arg[4] && SDL_RemovePath(arg + 4) ? PARSE_OK
                                                                                    : PARSE_INVALID,
               "Entry removed");
        return;
    }
    if (!strcmp(cmd, "next-error") || !strcmp(cmd, "previous-error")) {
        ParseStatus status = parse_diagnostic_visit(g->e, g->compilation, &g->diagnostic_line,
                                                    !strcmp(cmd, "previous-error"));
        if (status == PARSE_NOTFOUND)
            parse_editor_message(g->e, "No source locations found in the latest process output");
        report(g, status == PARSE_NOTFOUND ? PARSE_OK : status, NULL);
        return;
    }
    if (!strcmp(cmd, "cancel-process")) {
        parse_job_cancel(&g->job);
        parse_editor_message(g->e, "Cancellation requested");
        return;
    }
    if (!strcmp(cmd, "run-command") || !strcmp(cmd, "compile-project")) {
        report(g, parse_job_start_command(&g->job, arg), "Process started");
        return;
    }
    bool activate = !strcmp(cmd, "package-activate");
    if (activate || !strcmp(cmd, "eval-buffer")) {
#ifdef PARSE_HAVE_SCHEME
        ParseBuffer *current = parse_editor_view(g->e)->buffer;
        if (activate) {
            if (current != g->packages || !g->preview_id ||
                parse_buffer_id(current) != g->preview_id) {
                report(g, PARSE_OK, "Use package-show NAME and review the source first.");
                return;
            }
            if (!arg || strcmp(arg, "yes")) {
                report(g, PARSE_OK,
                       "Trusted Scheme runs in-process. Use package-activate yes after review.");
                return;
            }
            g->preview_id = 0;
        } else if (parse_buffer_generated(current)) {
            report(g, PARSE_OK,
                   "Generated text cannot be evaluated. Review package-show then use "
                   "package-activate yes.");
            return;
        }
        ParseString code = {0}, result = {0};
        ParseBuffer *b = parse_editor_view(g->e)->buffer;
        ParseStatus r = parse_buffer_copy(b, 0, parse_buffer_size(b), &code);
        if (!r)
            r = parse_scheme_eval(g->e, code.data, &result);
        parse_editor_message(g->e, result.data ? result.data : parse_status_string(r));
        parse_string_destroy(&code);
        parse_string_destroy(&result);
#else
        report(g, PARSE_UNSUPPORTED, NULL);
#endif
        return;
    }
    if (!strcmp(cmd, "compile-trusted-extension")) {
        if (!arg || strcmp(arg, "yes")) {
            parse_editor_message(g->e, "Trusted C runs in-process. Use compile-trusted-extension "
                                       "yes only for code you trust.");
            return;
        }
        const char *lib = getenv("PARSE_LIBTCC");
        if (!lib || !*lib) {
            parse_editor_message(g->e,
                                 "Set PARSE_LIBTCC to a trusted libtcc 0.9.27 shared library");
            return;
        }
        const char *sdk = getenv("PARSE_SDK");
        if (!sdk)
            sdk = "include";
        ParseString code = {0}, error = {0};
        ParseBuffer *b = parse_editor_view(g->e)->buffer;
        ParseStatus r = parse_buffer_copy(b, 0, parse_buffer_size(b), &code);
        if (!r)
            r = parse_native_compile(&g->native, lib, getenv("PARSE_TCC_ROOT"), sdk, code.data,
                                     &error);
        if (error.len)
            parse_editor_message(g->e, error.data);
        else
            report(g, r, "Native extension loaded (restart to unload)");
        parse_string_destroy(&code);
        parse_string_destroy(&error);
        return;
    }
    if (!strcmp(cmd, "compile-buffer") || !strcmp(cmd, "run-buffer")) {
        ParseBuffer *b = parse_editor_view(g->e)->buffer;
        const char *path = parse_buffer_path(b);
        if (!*path || parse_buffer_dirty(b)) {
            parse_editor_message(g->e, "Save the current file before execution");
            return;
        }
        if (parse_buffer_check_disk(b)) {
            report(g, PARSE_OK, "Source changed or unavailable. Review it before execution.");
            return;
        }
        if (*path == '-' || *path == '@') {
            report(g, PARSE_OK, "Use an absolute path for this filename before execution.");
            return;
        }
        const char *tcc = getenv("PARSE_TCC");
        if (!tcc || !*tcc)
            tcc = "tcc";
        const char *args[6] = {tcc, NULL, NULL, NULL, NULL, NULL};
        if (!strcmp(cmd, "run-buffer")) {
            const char *mode = parse_buffer_mode(b);
            if (!strcmp(mode, "scheme")) {
                run(g, "eval-buffer", NULL);
                return;
            }
            if (!strcmp(mode, "python")) {
                args[0] = "python3";
                args[1] = "--";
                args[2] = path;
            } else if (!strcmp(mode, "shell")) {
                args[0] = "sh";
                args[1] = "--";
                args[2] = path;
            } else if (!strcmp(mode, "c")) {
                args[1] = "-run";
                args[2] = path;
            } else {
                parse_editor_message(g->e, "No runner for this mode. Use M-x mode or run-command.");
                return;
            }
        } else {
            if (!arg || !*arg) {
                parse_editor_message(g->e, "Usage: M-x compile-buffer OUTPUT-PATH");
                return;
            }
            SDL_PathInfo info;
            if (SDL_GetPathInfo(arg, &info)) {
                parse_editor_message(g->e, "Output path already exists");
                return;
            }
            const char *cc = getenv("PARSE_CC");
            if (cc && *cc)
                args[0] = cc;
            args[1] = path;
            args[2] = "-o";
            args[3] = arg;
        }
        report(g, parse_job_start(&g->job, args), "Process started");
        return;
    }
#ifdef PARSE_HAVE_SYNTAX
    if (!strcmp(cmd, "syntax-node-at") || !strcmp(cmd, "select-syntax-node")) {
        ParseView *v = parse_editor_view(g->e);
        if (strcmp(parse_buffer_mode(v->buffer), "c")) {
            parse_editor_message(g->e, "Tree-sitter commands require C mode. Use M-x mode c.");
            return;
        }
        if (!g->syntax)
            g->syntax = parse_syntax_create();
        ParseString type = {0};
        size_t a, z;
        ParseStatus r = g->syntax ? parse_syntax_update(g->syntax, v->buffer) : PARSE_NOMEM;
        if (!r)
            r = parse_syntax_node(g->syntax, v->cursor, &a, &z, &type);
        if (!r) {
            parse_editor_message(g->e, type.data);
            if (!strcmp(cmd, "select-syntax-node")) {
                v->mark = a;
                v->cursor = z;
                v->selecting = true;
            }
        } else
            report(g, r, NULL);
        parse_string_destroy(&type);
        return;
    }
#endif
    bool quitting = !strcmp(cmd, "quit");
    ParseStatus r = parse_editor_command(g->e, cmd, arg);
    if (r == PARSE_CONFLICT && quitting)
        begin_prompt(g, PROMPT_QUIT);
    else if (r == PARSE_CONFLICT && !strcmp(cmd, "save-buffer"))
        report(g, PARSE_OK,
               "File changed, missing or already exists. Use M-x save-as with a new name.");
    else if (r == PARSE_CONFLICT && (!strcmp(cmd, "kill-buffer") || !strcmp(cmd, "revert-buffer")))
        report(g, PARSE_OK, "Save or undo changes first.");
    else
        report(g, r, NULL);
}
static void submit(Gui *g) {
    Prompt p = g->prompt;
    ParseString s = g->input;
    g->input = (ParseString){0};
    g->prompt = PROMPT_NONE;
    g->redraw = true;
    const char *arg = s.data ? s.data : "";
    switch (p) {
    case PROMPT_COMMAND: {
        char *space = s.data ? strchr(s.data, ' ') : NULL;
        if (space) {
            *space = 0;
            run(g, s.data, space + 1);
        } else {
            const char *items[6];
            g->input = s;
            size_t n = candidates(g, items, 6);
            g->input = (ParseString){0};
            const char *command = n ? items[g->candidate < (int)n ? g->candidate : 0] : arg;
            if (*command)
                run(g, command, NULL);
        }
        break;
    }
    case PROMPT_OPEN:
        run(g, "find-file", arg);
        break;
    case PROMPT_SAVE:
        run(g, "save-buffer", arg);
        break;
    case PROMPT_SEARCH:
        run(g, "search", arg);
        break;
    case PROMPT_EVAL:
        run(g, "eval-expression", arg);
        break;
    case PROMPT_FUNCTION:
        run(g, "describe-function", arg);
        break;
    case PROMPT_VARIABLE:
        run(g, "describe-variable", arg);
        break;
    case PROMPT_QUIT:
        if (!strcmp(arg, "yes"))
            g->e->quit_requested = true;
        break;
    default:
        break;
    }
    parse_string_destroy(&s);
}
static void key(Gui *g, const SDL_KeyboardEvent *k) {
    g->suppress[0] = 0;
    SDL_Keycode c = k->key;
    if ((k->mod & (SDL_KMOD_CTRL | SDL_KMOD_ALT)) || c == SDLK_ESCAPE || c == SDLK_LEFT ||
        c == SDLK_RIGHT || c == SDLK_UP || c == SDLK_DOWN || c == SDLK_HOME || c == SDLK_END ||
        g->prompt != PROMPT_NONE)
        g->typed_at = 0;
    bool ctrl = (k->mod & SDL_KMOD_CTRL) != 0, alt = (k->mod & SDL_KMOD_ALT) != 0,
         shift = (k->mod & SDL_KMOD_SHIFT) != 0;
    if (c == SDLK_ESCAPE || (ctrl && c == SDLK_G)) {
        g->prompt = PROMPT_NONE;
        parse_string_destroy(&g->input);
        run(g, "cancel", NULL);
        return;
    }
    if (g->prompt != PROMPT_NONE) {
        if (c == SDLK_RETURN || c == SDLK_KP_ENTER) {
            submit(g);
            return;
        }
        if (c == SDLK_BACKSPACE && g->input.len) {
            size_t n = parse_utf8_last_cluster(g->input.data, g->input.len);
            g->input.len = n;
            g->input.data[n] = 0;
            g->candidate = 0;
        } else if (g->prompt == PROMPT_COMMAND) {
            const char *items[6];
            size_t n = candidates(g, items, 6);
            if (c == SDLK_DOWN && n)
                g->candidate = (g->candidate + 1) % (int)n;
            else if (c == SDLK_UP && n)
                g->candidate = (g->candidate + (int)n - 1) % (int)n;
            else if (c == SDLK_TAB && n)
                parse_string_set(&g->input, items[g->candidate < (int)n ? g->candidate : 0],
                                 strlen(items[g->candidate < (int)n ? g->candidate : 0]));
        }
        g->redraw = true;
        return;
    }
    if (!ctrl && !alt && !g->e->pending_keys.len && settings_key(g, c))
        return;
    if (ctrl && shift && c == SDLK_C) {
        run(g, "copy-region", NULL);
        return;
    }
    if (ctrl && shift && c == SDLK_V) {
        run(g, "paste", NULL);
        return;
    }
    if (ctrl || alt || g->e->pending_keys.len || (c >= SDLK_F1 && c <= SDLK_F12)) {
        char seq[64], keyname[32];
        const char *raw = SDL_GetKeyName(c);
        if (c == SDLK_SPACE)
            raw = "Space";
        if (alt && c == SDLK_SEMICOLON && shift)
            raw = ":";
        snprintf(keyname, sizeof keyname, "%s", raw);
        if (strlen(keyname) == 1 && keyname[0] != ':')
            keyname[0] = (char)tolower((unsigned char)keyname[0]);
        snprintf(seq, sizeof seq, "%s%s%s%s", ctrl ? "C-" : "", alt ? "M-" : "",
                 shift && ctrl ? "S-" : "", keyname);
        bool handled = false;
        const char *cmd = NULL;
        ParseStatus r = parse_editor_key(g->e, seq, &handled, &cmd);
        if (r) {
            report(g, r, NULL);
            return;
        }
        if (handled) {
            if (!ctrl && !alt && strlen(keyname) == 1)
                snprintf(g->suppress, sizeof g->suppress, "%c", keyname[0]);
            if (cmd)
                run(g, cmd, NULL);
            g->redraw = true;
            return;
        }
        if (ctrl || alt)
            return;
    }
    if ((c == SDLK_F5 || c == SDLK_BACKSPACE) &&
        parse_editor_view(g->e)->buffer == g->directory.buffer) {
        run(g, c == SDLK_F5 ? "directory-refresh" : "directory-parent", NULL);
        return;
    }
    if ((c == SDLK_RETURN || c == SDLK_KP_ENTER) &&
        parse_editor_view(g->e)->buffer == g->directory.buffer) {
        ParseView *v = parse_editor_view(g->e);
        const ParseDirectoryEntry *entry =
            parse_directory_entry(&g->directory, parse_buffer_line_at(v->buffer, v->cursor));
        if (entry) {
            ParseString path = {0};
            if (!parse_string_append(&path, entry->path.data, entry->path.len)) {
                if (entry->type == SDL_PATHTYPE_DIRECTORY)
                    report(g, parse_directory_open(&g->directory, g->e, path.data), NULL);
                else
                    report(g, parse_editor_new(g->e, path.data), NULL);
            }
            parse_string_destroy(&path);
        }
        return;
    }
    ParseView *v = parse_editor_view(g->e);
    bool moving = c == SDLK_LEFT || c == SDLK_RIGHT || c == SDLK_UP || c == SDLK_DOWN ||
                  c == SDLK_HOME || c == SDLK_END;
    if (moving && shift && !v->selecting) {
        v->mark = v->cursor;
        v->selecting = true;
    } else if (moving && !shift)
        v->selecting = false;
    switch (c) {
    case SDLK_LEFT:
        run(g, "backward-char", NULL);
        break;
    case SDLK_RIGHT:
        run(g, "forward-char", NULL);
        break;
    case SDLK_UP:
        run(g, "previous-line", NULL);
        break;
    case SDLK_DOWN:
        run(g, "next-line", NULL);
        break;
    case SDLK_HOME:
        run(g, "beginning-of-line", NULL);
        break;
    case SDLK_END:
        run(g, "end-of-line", NULL);
        break;
    case SDLK_BACKSPACE:
        run(g, "backward-delete-char", NULL);
        break;
    case SDLK_DELETE:
        run(g, "delete-char", NULL);
        break;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: {
        const char *s = parse_buffer_crlf(v->buffer) ? "\r\n" : "\n";
        report(g, parse_editor_insert(g->e, s, strlen(s)), NULL);
        break;
    }
    case SDLK_TAB:
        report(g, parse_editor_insert(g->e, "    ", 4), NULL);
        break;
    default:
        break;
    }
}
static void event(Gui *g, SDL_Event *ev) {
    switch (ev->type) {
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
    case SDL_EVENT_QUIT:
        run(g, "quit", NULL);
        break;
    case SDL_EVENT_RENDER_DEVICE_RESET:
    case SDL_EVENT_RENDER_TARGETS_RESET:
        g->font_size = 0;
        g->redraw = true;
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_EXPOSED:
        g->redraw = true;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        g->typed_at = 0;
        parse_string_destroy(&g->preedit);
        g->redraw = true;
        break;
    case SDL_EVENT_TEXT_EDITING: {
        g->typed_at = 0;
        const char *text = ev->edit.text ? ev->edit.text : "";
        if (parse_string_set(&g->preedit, text, strlen(text)))
            parse_string_destroy(&g->preedit);
        g->preedit_start = text_offset(&g->preedit, 0, ev->edit.start);
        g->preedit_end = ev->edit.length > 0
                             ? text_offset(&g->preedit, g->preedit_start, ev->edit.length)
                             : g->preedit_start;
        g->redraw = true;
        g->follow = true;
        break;
    }
    case SDL_EVENT_KEY_DOWN:
        if (g->preedit.len) {
            if (ev->key.key == SDLK_ESCAPE) {
                SDL_ClearComposition(g->window);
                parse_string_destroy(&g->preedit);
                g->redraw = true;
            }
            break;
        }
        key(g, &ev->key);
        break;
    case SDL_EVENT_TEXT_INPUT:
        parse_string_destroy(&g->preedit);
        if (g->suppress[0] && !strcmp(g->suppress, ev->text.text)) {
            g->suppress[0] = 0;
            break;
        }
        if (g->prompt != PROMPT_NONE) {
            parse_string_append(&g->input, ev->text.text, strlen(ev->text.text));
            g->candidate = 0;
            g->redraw = true;
        } else {
            Uint64 now = SDL_GetTicks();
            bool join = g->typed_at && now - g->typed_at <= 750;
            ParseStatus status =
                parse_editor_type(g->e, ev->text.text, strlen(ev->text.text), join);
            g->typed_at = status ? 0 : now;
            report(g, status, NULL);
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL: {
        ParseView *v = parse_editor_view(g->e);
        int n = (int)(ev->wheel.y * 3.0f);
        if (n > 0) {
            size_t k = (size_t)n;
            v->top_line = k > v->top_line ? 0 : v->top_line - k;
        } else if (n < 0)
            v->top_line =
                min_size(v->top_line + (size_t)(-n), parse_buffer_line_count(v->buffer) - 1);
        g->follow = false;
        g->redraw = true;
        break;
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        g->typed_at = 0;
        float x = ev->button.x / (float)g->scale, y = ev->button.y / (float)g->scale;
        for (int i = 0; i < g->e->view_count; i++) {
            SDL_FRect r = g->rects[i];
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h - g->row_h) {
                g->e->active = i;
                ParseView *v = parse_editor_view(g->e);
                size_t line = min_size(v->top_line + (size_t)((y - r.y) / g->row_h),
                                       parse_buffer_line_count(v->buffer) - 1),
                       p = parse_buffer_line_start(v->buffer, line),
                       end = parse_buffer_line_end(v->buffer, line);
                float gutter = g->e->numbers == PARSE_NUMBERS_OFF ? 8 : 7 * g->char_w;
                ParseString visible = {0};
                float origin = r.x + gutter;
                if (visible_line(g, v, r, line, &p, end, &visible, &origin)) {
                    v->cursor = hit_test(g, v, p, &visible, x - origin);
                    v->selecting = false;
                }
                parse_string_destroy(&visible);
                g->redraw = true;
                break;
            }
        }
        break;
    }
    default:
        break;
    }
}
int parse_gui_run(ParseEditor *e, bool software, bool smoke) {
    SDL_SetAppMetadata("Parse", PARSE_VERSION, "io.github.InsAnKiNg99.Parse");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    Gui g = {.e = e, .scale = 1, .row_h = 14, .char_w = 8, .follow = true, .redraw = true};
    g.window = SDL_CreateWindow("Parse", 1100, 720,
                                SDL_WINDOW_RESIZABLE | (smoke ? SDL_WINDOW_HIDDEN : 0));
    if (!g.window) {
        fprintf(stderr, "Window: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    SDL_IOStream *stream = SDL_IOFromConstMem(parse_icon_bmp, sizeof parse_icon_bmp);
    SDL_Surface *icon = stream ? SDL_LoadBMP_IO(stream, true) : NULL;
    bool decoded_icon = icon && icon->w == 64 && icon->h == 64;
    if (decoded_icon)
        SDL_SetWindowIcon(g.window, icon);
    if (icon)
        SDL_DestroySurface(icon);
    g.renderer = SDL_CreateRenderer(g.window, software ? "software" : NULL);
    if (!g.renderer && !software)
        g.renderer = SDL_CreateRenderer(g.window, "software");
    if (!g.renderer) {
        fprintf(stderr, "Renderer: %s\n", SDL_GetError());
        SDL_DestroyWindow(g.window);
        SDL_Quit();
        return 1;
    }
#ifdef PARSE_HAVE_TTF
    if (TTF_Init()) {
        text_open(&g.text, (float)e->font_size);
        if (!g.text.primary)
            parse_editor_message(e, "Font unavailable: set PARSE_FONT to a TTF font");
    }
#else
    parse_editor_message(e, "Bitmap fallback — install SDL3_ttf for Unicode glyph rendering");
#endif
    parse_native_init(&g.native, e);
    SDL_StartTextInput(g.window);
    g.verify_frame = smoke;
    draw(&g);
    int exit_code = 0;
    if (smoke) {
#ifdef PARSE_HAVE_TTF
        if (g.text.primary) {
            Uint64 draws = g.text.draws, hits = g.text.hits;
            draw(&g);
            if (!draws || g.text.hits == hits || g.text.draws == draws)
                exit_code = 1;
            SDL_Event reset = {.type = SDL_EVENT_RENDER_DEVICE_RESET};
            event(&g, &reset);
            if (!g.redraw || g.font_size)
                exit_code = 1;
            draw(&g);
            if (!g.text.bytes || g.text.bytes > TEXT_BYTES)
                exit_code = 1;
            printf("Renderer text draws %llu, cache hits %llu, fallback fonts %zu\n",
                   (unsigned long long)g.text.draws, (unsigned long long)g.text.hits, g.text.count);
        }
#endif
        if (!decoded_icon) {
            fprintf(stderr, "Cannot decode embedded window icon\n");
            exit_code = 1;
        }
        const char *expected = getenv("PARSE_EXPECT_RENDERER");
        const char *actual = SDL_GetRendererName(g.renderer);
        printf("SDL renderer: %s, frame check: %s\n", actual ? actual : "unknown",
               g.frame_ok ? "passed" : "failed");
        if (!g.frame_ok || (expected && *expected && (!actual || strcmp(expected, actual))))
            exit_code = 1;
        if (parse_editor_new(e, NULL))
            exit_code = 1;
        else {
            ParseBuffer *doc = parse_editor_view(e)->buffer;
            /* A short extension name can follow more than six fuzzy matches. */
            ParseCommand exact = *(ParseCommand *)parse_vector_at(&e->commands, 0);
            exact.name = "e";
            const char *items[6];
            if (parse_editor_register(e, &exact) || parse_string_set(&g.input, "e", 1) ||
                !candidates(&g, items, 6) || strcmp(items[0], "e"))
                exit_code = 1;
            parse_string_destroy(&g.input);
            SDL_KeyboardEvent shift = {.key = SDLK_LSHIFT, .mod = SDL_KMOD_SHIFT};
            key(&g, &shift);
            if (parse_editor_view(e)->selecting)
                exit_code = 1;
            if (parse_editor_bind(e, "F7", "split-window-right"))
                exit_code = 1;
            int before = e->view_count;
            SDL_KeyboardEvent split = {.key = SDLK_F7};
            key(&g, &split);
            if (e->view_count != before + 1 || parse_editor_close_view(e))
                exit_code = 1;
            SDL_Event compose = {.edit = {.type = SDL_EVENT_TEXT_EDITING,
                                          .text = "\xe4\xbd\xa0ni",
                                          .start = 1,
                                          .length = 1}};
            SDL_Event enter = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = SDLK_RETURN}};
            SDL_Event commit = {.text = {.type = SDL_EVENT_TEXT_INPUT, .text = "\xe4\xbd\xa0"}};
            event(&g, &compose);
            event(&g, &enter);
            draw(&g);
            if (g.preedit_start != 3 || g.preedit_end != 4 || parse_buffer_dirty(doc) ||
                parse_buffer_size(doc))
                exit_code = 1;
            event(&g, &commit);
            if (g.preedit.len || parse_buffer_size(doc) != 3 ||
                parse_editor_command(e, "undo", NULL) || parse_buffer_size(doc))
                exit_code = 1;
            begin_prompt(&g, PROMPT_SEARCH);
            event(&g, &compose);
            draw(&g);
            event(&g, &commit);
            if (g.preedit.len || g.input.len != 3 || parse_buffer_size(doc))
                exit_code = 1;
            SDL_Event cluster = {.text = {.type = SDL_EVENT_TEXT_INPUT, .text = "e\xcc\x81"}};
            SDL_KeyboardEvent back = {.key = SDLK_BACKSPACE};
            event(&g, &cluster);
            key(&g, &back);
            if (g.input.len != 3)
                exit_code = 1;
            g.prompt = PROMPT_NONE;
            parse_string_destroy(&g.input);
            ParseView *current = parse_editor_view(e);
            const char combined[] = "e\xcc\x81W";
            if (parse_editor_insert(e, combined, sizeof combined - 1))
                exit_code = 1;
            draw(&g);
            float margin = e->numbers == PARSE_NUMBERS_OFF ? 8 : 7 * g.char_w;
            SDL_Event click = {
                .button = {.type = SDL_EVENT_MOUSE_BUTTON_DOWN,
                           .x = (g.rects[e->active].x + margin + width(&g, combined, 3) * 0.85f) *
                                (float)g.scale,
                           .y = (g.rects[e->active].y + 2) * (float)g.scale}};
            event(&g, &click);
            if (current->cursor != 3 || parse_editor_command(e, "undo", NULL))
                exit_code = 1;
#ifdef PARSE_HAVE_TTF
            if (g.text.primary) {
                const char urdu[] = "پاکستان";
                if (parse_editor_insert(e, urdu, sizeof urdu - 1))
                    exit_code = 1;
                draw(&g);
                click.button.x = g.rects[e->active].x + g.rects[e->active].w - 3;
                event(&g, &click);
                if (current->cursor != 0)
                    exit_code = 1;
                click.button.x = g.rects[e->active].x + margin;
                event(&g, &click);
                if (current->cursor != sizeof urdu - 1 || parse_editor_command(e, "undo", NULL))
                    exit_code = 1;
                printf("Unicode cursor and click checks: %s\n", exit_code ? "failed" : "passed");
            }
#endif
            char long_line[10002];
            for (size_t i = 0; i < sizeof long_line; i += 3)
                memcpy(long_line + i, "\xe4\xbd\xa0", 3);
            if (parse_editor_insert(e, long_line, sizeof long_line))
                exit_code = 1;
            draw(&g);
            ParseView *view = parse_editor_view(e);
            if (!view->left_byte || view->left_byte % 3 || view->left_byte > view->cursor ||
                view->cursor - view->left_byte > 4096)
                exit_code = 1;
            view->cursor = 0;
            draw(&g);
            if (view->left_byte)
                exit_code = 1;
        }
#if defined(PARSE_HAVE_SCHEME) && defined(PARSE_HAVE_PACKAGE_TOOL)
        const char *sample = "(set-option! 'line-numbers 'relative)";
        e->numbers = PARSE_NUMBERS_OFF;
        if (parse_editor_output(e, &g.packages, "*packages*", sample, strlen(sample)))
            exit_code = 1;
        else {
            run(&g, "package-activate", "yes");
            g.preview_id = parse_buffer_id(g.packages);
            run(&g, "eval-buffer", NULL);
            run(&g, "package-activate", NULL);
            if (e->numbers != PARSE_NUMBERS_OFF)
                exit_code = 1;
            run(&g, "package-activate", "yes");
            if (e->numbers != PARSE_NUMBERS_RELATIVE || g.preview_id)
                exit_code = 1;
        }
#endif
        ParseLineNumbers initial = e->numbers;
        bool light = e->light;
        int size = e->font_size;
        size_t buffers = e->buffers.len;
        ParseBuffer *before_settings = parse_editor_view(e)->buffer;
        parse_alloc_fail_after(3);
        ParseStatus failed = refresh_settings(&g, 2);
        parse_alloc_fail_after(SIZE_MAX);
        if (failed != PARSE_NOMEM || e->buffers.len != buffers || g.settings ||
            parse_editor_view(e)->buffer != before_settings)
            exit_code = 1;
        run(&g, "customize", NULL);
        run(&g, "customize", NULL);
        parse_alloc_fail_after(0);
        settings_key(&g, SDLK_RIGHT);
        parse_alloc_fail_after(SIZE_MAX);
        if (e->numbers != initial)
            exit_code = 1;
        SDL_Keycode keys[] = {SDLK_RIGHT, SDLK_DOWN, size == 48 ? SDLK_LEFT : SDLK_RIGHT, SDLK_DOWN,
                              SDLK_RETURN};
        for (size_t i = 0; i < sizeof keys / sizeof *keys; i++) {
            SDL_KeyboardEvent event_key = {.key = keys[i]};
            key(&g, &event_key);
        }
        draw(&g);
        if (!g.settings || e->buffers.len != buffers + 1 || e->numbers == initial ||
            e->font_size == size || e->light == light) {
            fprintf(stderr, "Settings interaction failed\n");
            exit_code = 1;
        }
    } else
        while (!e->quit_requested) {
            SDL_Event ev;
            if (SDL_WaitEventTimeout(&ev, 100)) {
                event(&g, &ev);
                while (SDL_PollEvent(&ev))
                    event(&g, &ev);
            }
            int code = 0;
            if (parse_job_poll(&g.job, &code)) {
                ParseString output = {0};
                if (g.package_job && g.job.truncated) {
                    parse_editor_message(e,
                                         "Package output exceeds 1 MiB. Use parse-pkg directly.");
                } else {
                    ParseStatus status = parse_job_output(&g.job, &output);
                    if (!status)
                        status =
                            parse_editor_output(e, g.package_job ? &g.packages : &g.compilation,
                                                g.package_job ? "*packages*" : "*compilation*",
                                                output.data, output.len);
                    if (!status && !g.package_job)
                        g.diagnostic_line = SIZE_MAX;
                    if (!status && g.package_job && g.showing_source && !code && output.len &&
                        output.len == g.job.bytes.len &&
                        !memcmp(output.data, g.job.bytes.data, output.len))
                        g.preview_id = parse_buffer_id(g.packages);
                    char msg[96];
                    snprintf(msg, sizeof msg, "Process exited: %d%s", code,
                             code && !g.package_job ? "   M-x next-error to visit source" : "");
                    report(&g, status, msg);
                }
                g.package_job = g.showing_source = false;
                parse_string_destroy(&output);
                g.redraw = true;
            }
            if (g.redraw)
                draw(&g);
        }
    parse_native_destroy(&g.native);
    parse_job_destroy(&g.job);
    parse_directory_destroy(&g.directory);
#ifdef PARSE_HAVE_SYNTAX
    parse_syntax_destroy(g.syntax);
#endif
    SDL_StopTextInput(g.window);
    parse_string_destroy(&g.input);
    parse_string_destroy(&g.preedit);
#ifdef PARSE_HAVE_TTF
    text_close(&g.text);
    TTF_Quit();
#endif
    SDL_DestroyRenderer(g.renderer);
    SDL_DestroyWindow(g.window);
    SDL_Quit();
    return exit_code;
}
