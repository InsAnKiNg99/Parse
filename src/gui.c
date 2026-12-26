#include "parse/gui.h"
#include "parse/config.h"
#include "parse/diagnostics.h"
#include "parse/native.h"
#include "parse/package.h"
#include "parse/platform.h"
#include "parse/services.h"
#include "parse_icon.h"
#include "path_complete.h"
#include "prompt_edit.h"
#ifdef PARSE_HAVE_IBUS
#include "ibus_x11.h"
#endif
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
    PROMPT_THEME,
    PROMPT_OPEN,
    PROMPT_CREATE,
    PROMPT_SAVE,
    PROMPT_SEARCH,
    PROMPT_EVAL,
    PROMPT_FUNCTION,
    PROMPT_VARIABLE,
    PROMPT_ARGUMENT,
    PROMPT_REPLACEMENT,
    PROMPT_QUIT
} Prompt;
typedef struct {
    ParseEditor *e;
    SDL_Window *window;
    SDL_Renderer *renderer;
#ifdef PARSE_HAVE_IBUS
    ParseIBus *im;
#endif
    Prompt prompt;
    PromptSelection prompt_sel;
    PathMatches paths;
    const char *hint;
    int history_index;
    ParseString draft;
    ParseJob job;
    bool package_job, showing_source;
    ParseBuffer *packages;
    uint64_t preview_id;
    ParseNative native;
    ParseDirectory directory;
    ParseBuffer *settings, *compilation;
    size_t diagnostic_line;
    ParseString input, preedit, replacement;
    char argument_command[64];
    const char *argument_label;
    ParseBuffer *help, *listing, *plan;
    uint64_t return_buffer, settings_origin, directory_origin;
    ParseVector listing_ids;
    size_t page_start, total_matches, paint_theme;
    bool dragging;
    float wheel_zoom, wheel_lines;
    size_t preedit_start, preedit_end;
    Uint64 typed_at;
    unsigned compositions, commits;
    int candidate;
    float char_w, row_h;
    int scale, font_size;
    float display_scale;
    SDL_FRect rects[PARSE_MAX_VIEWS];
    bool follow, redraw, captured, verify_frame, frame_ok;
    char suppress[16];
    bool name_completed;
#ifdef PARSE_HAVE_TTF
    TextRenderer text;
#endif
} Gui;
static SDL_Color col(Gui *g, int which) {
    uint32_t rgb =
        g->e->colors[which] ? g->e->colors[which] - 1u : parse_themes[g->paint_theme].rgb[which];
    return (SDL_Color){(Uint8)(rgb >> 16), (Uint8)(rgb >> 8), (Uint8)rgb, 255};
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
    float density = SDL_GetWindowDisplayScale(g->window);
    if (!(density > 0))
        density = 1;
    if (g->font_size == g->e->font_size && density == g->display_scale)
        return;
    g->display_scale = density;
    g->font_size = g->e->font_size;
#ifdef PARSE_HAVE_TTF
    if (g->text.primary) {
        text_reset(&g->text, g->renderer, SDL_roundf((float)g->font_size * density));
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
static void safe_display(Gui *g, ParseString *s) {
#ifdef PARSE_HAVE_TTF
    if (g->text.engine)
        return;
#else
    (void)g;
#endif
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
/* One logical selection can cover several disconnected visual ranges. */
static void paint_range(Gui *g, const ParseString *s, size_t a, size_t z, float x, float y,
                        int style) {
    if (a >= z)
        return;
#ifdef PARSE_HAVE_TTF
    const BidiLine *line = text_layout(&g->text, s->data, s->len);
    if (line) {
        SDL_Rect bounds;
        bool clipped =
            SDL_RenderClipEnabled(g->renderer) && SDL_GetRenderClipRect(g->renderer, &bounds);
        for (size_t i = 0; i < line->count; i++) {
            const BidiRun *piece = &line->runs[i];
            if (piece->hidden || a >= piece->end || z <= piece->start)
                continue;
            if (clipped && (x + piece->x + piece->width < (float)bounds.x ||
                            x + piece->x > (float)(bounds.x + bounds.w)))
                continue;
            float first = text_piece_position(&g->text, s->data, piece, a);
            float last = text_piece_position(&g->text, s->data, piece, z);
            float left = x + SDL_min(first, last), w = SDL_fabsf(last - first);
            if (!style)
                fill(g, (SDL_FRect){left, y, w, g->row_h}, 5);
            else {
                /* Clip the original shaping. Re-shaping a substring could change joins or bidi
                 * order. */
                SDL_Rect prev, clip,
                    span = {(int)SDL_floorf(left), (int)y, (int)SDL_ceilf(w), (int)g->row_h};
                SDL_GetRenderClipRect(g->renderer, &prev);
                if (SDL_GetRectIntersection(&prev, &span, &clip)) {
                    SDL_SetRenderClipRect(g->renderer, &clip);
                    text_draw_piece(&g->text, s->data, piece, col(g, style), x, y);
                    SDL_SetRenderClipRect(g->renderer, &prev);
                }
            }
        }
        return;
    }
#endif
    if (style) {
        char saved = s->data[z];
        s->data[z] = 0;
        label(g, x + width(g, s->data, a), y, s->data + a, style);
        s->data[z] = saved;
    } else {
        float first = position(g, s->data, s->len, a), last = position(g, s->data, s->len, z);
        fill(g, (SDL_FRect){x + SDL_min(first, last), y, SDL_fabsf(last - first), g->row_h}, 5);
    }
}
/* Preedit belongs to the input method. Only committed text changes a document. */
static void caret(Gui *g, float x, float y) {
    if (g->preedit.len) {
        float w = width(g, g->preedit.data, g->preedit.len);
        fill(g, (SDL_FRect){x, y, w + 2, g->row_h}, 1);
        float first = position(g, g->preedit.data, g->preedit.len, g->preedit_start);
        paint_range(g, &g->preedit, g->preedit_start, g->preedit_end, x, y, 0);
        label(g, x, y, g->preedit.data, 2);
        fill(g, (SDL_FRect){x, y + g->row_h - 2, w, 1}, 4);
        x += first;
    }
    /* Painting uses renderer pixels. SDL and IBus expect window coordinates. */
    float wx, wy, bottom;
    if (!SDL_RenderCoordinatesToWindow(g->renderer, x, y, &wx, &wy) ||
        !SDL_RenderCoordinatesToWindow(g->renderer, x, y + g->row_h, NULL, &bottom))
        return;
    SDL_Rect area = {(int)wx, (int)wy, 2, (int)SDL_ceilf(bottom - wy)};
    SDL_SetTextInputArea(g->window, &area, 0);
#ifdef PARSE_HAVE_IBUS
    parse_ibus_caret(g->im, area);
#endif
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
    safe_display(g, &s);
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
    safe_display(g, s);
#ifdef PARSE_HAVE_TTF
    size_t start = parse_buffer_line_start(b, line);
    const BidiLine *layout = NULL;
    if (g->text.engine && s->len && end - start > s->len) {
        /* Use full context on ordinary long lines. For very large lines take
           a bounded region with context on either side of the viewport. */
        size_t base = start, limit = end;
        if (end - start > BIDI_CONTEXT_LIMIT) {
            size_t lead = min_size(*at - start, (BIDI_CONTEXT_LIMIT - s->len) / 2);
            base = parse_buffer_snap(b, *at - lead, true);
            limit = base + min_size(end - base, BIDI_CONTEXT_LIMIT);
            if (limit < end)
                limit = parse_buffer_snap(b, limit, false);
        }
        ParseString paragraph = {0};
        if (base <= *at && limit >= *at + s->len &&
            !parse_buffer_copy(b, base, limit - base, &paragraph)) {
            BidiBase direction = BIDI_AUTO;
            if (base > start) {
                ParseString prefix = {0};
                if (!parse_buffer_copy(b, start, min_size(end - start, 4096), &prefix))
                    direction = bidi_first_strong(prefix.data, prefix.len);
                parse_string_destroy(&prefix);
            }
            layout = text_window_direction(&g->text, s->data, s->len, paragraph.data, paragraph.len,
                                           *at - base, direction);
        }
        parse_string_destroy(&paragraph);
    }
    if (!layout)
        layout = text_layout(&g->text, s->data, s->len);
    if (layout) {
        float left = *x, right = r.x + r.w - 3;
        if (layout->rtl)
            *x = right - layout->width;
        if (line == parse_buffer_line_at(b, v->cursor) && v->cursor >= *at &&
            v->cursor - *at <= s->len) {
            float pos = *x + position(g, s->data, s->len, v->cursor - *at);
            if (pos < left)
                *x += left - pos;
            else if (pos > right)
                *x -= pos - right;
        }
    }
#else
    (void)x;
#endif
    return true;
}

static size_t hit_test(Gui *g, ParseView *v, size_t at, const ParseString *s, float local) {
    /* Compare measured positions at grapheme boundaries, including zero-width joins. */
    size_t low = 0, high = s->len;
    float left = position(g, s->data, s->len, 0), right = position(g, s->data, s->len, s->len);
#ifdef PARSE_HAVE_TTF
    const BidiLine *layout = text_layout(&g->text, s->data, s->len);
    const BidiRun *piece = NULL;
    if (layout) {
        for (size_t i = 0; i < layout->count; i++) {
            const BidiRun *p = &layout->runs[i];
            if (p->hidden || !p->width)
                continue;
            piece = p;
            if (local <= p->x + p->width)
                break;
        }
        if (!piece)
            return at;
        low = piece->start;
        high = piece->end;
        left = text_piece_position(&g->text, s->data, piece, low);
        right = text_piece_position(&g->text, s->data, piece, high);
    }
#endif
    bool rtl = left > right;
    while (low < high) {
        size_t mid = parse_buffer_snap(v->buffer, at + low + (high - low) / 2, false) - at;
        if (mid <= low)
            mid = parse_buffer_next(v->buffer, at + low) - at;
        if (mid >= high)
            break;
        float x =
#ifdef PARSE_HAVE_TTF
            piece ? text_piece_position(&g->text, s->data, piece, mid) :
#endif
                  position(g, s->data, s->len, mid);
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
    ParseSyntax *syntax = NULL;
    bool colored = !parse_editor_syntax(e, b, &syntax);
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
                paint_range(g, &s, from, to, x, y, 0);
                if (z > end && at + s.len == end) {
                    float edge = position(g, s.data, s.len, s.len);
                    fill(g,
                         (SDL_FRect){x + edge - (s.len && edge == 0 ? g->char_w : 0), y, g->char_w,
                                     g->row_h},
                         5);
                }
            }
            label(g, x, y, s.data, 2);
#ifdef PARSE_HAVE_SYNTAX
            if (colored && !parse_syntax_spans(syntax, at, at + s.len, &spans)) {
                for (size_t k2 = 0; k2 < spans.len; k2++) {
                    ParseSyntaxSpan *span = parse_vector_at(&spans, k2);
                    size_t left = span->start - at, right = span->end - at;
                    if (right <= s.len && left < right)
                        paint_range(g, &s, left, right, x, y, (int)span->style);
                }
            }
#endif

            if (idx == e->active && l == line) {
                float cx = x + position(g, s.data, s.len, min_size(v->cursor - at, s.len));
                if (g->prompt == PROMPT_NONE)
                    caret(g, cx, y);
            }
            SDL_SetRenderClipRect(g->renderer, &clip);
#ifdef PARSE_HAVE_TTF
            text_finish_window(&g->text);
#endif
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
    snprintf(status, sizeof status, " %s%s   %zu:%zu   %s  UTF-8  %s%s",
             parse_buffer_dirty(b) ? "* " : "", basename_parse(parse_buffer_name(b)), line + 1,
             parse_buffer_column(b, v->cursor) + 1, parse_buffer_mode(b),
             parse_buffer_crlf(b) ? "CRLF" : "LF", parse_buffer_generated(b) ? "  read only" : "");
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
typedef struct {
    const char *name, *doc, *prompt;
} GuiCommand;
static const GuiCommand extra[] = {
    {"execute-command", "Open the M-x palette", NULL},
    {"quit-window", "Return from a generated buffer or close a split", NULL},
    {"list-commands", "List commands including extensions", NULL},
    {"list-buffers", "List open documents and buffer numbers", NULL},
    {"describe-bindings", "Show shortcuts for this keymap", NULL},
    {"describe-key", "Look up a shortcut such as C-x C-f", "Key sequence: "},
    {"describe-function", "Show command help", NULL},
    {"describe-variable", "Show a setting", NULL},
    {"set-variable", "Set an option with NAME VALUE", "Variable and value: "},
    {"copy-region", "Copy selection to clipboard", NULL},
    {"cut-region", "Copy selection then delete it", NULL},
    {"kill-line", "Cut to end of line, or cut the line break", NULL},
    {"paste", "Insert clipboard text", NULL},
    {"save-as", "Save under a new path", NULL},
    {"page-up", "Move up one page", NULL},
    {"page-down", "Move down one page", NULL},
    {"toggle-fullscreen", "Toggle fullscreen", NULL},
    {"open-directory", "Browse a directory (default is current directory)", NULL},
    {"directory-refresh", "Refresh the directory listing", NULL},
    {"directory-parent", "Visit parent directory", NULL},
    {"compile-buffer", "Compile current file to a new output path", "Output path: "},
    {"run-command", "Start an external program", "Command: "},
    {"compile-project", "Run a project build command", "Build command: "},
    {"next-error", "Visit next compiler diagnostic", NULL},
    {"previous-error", "Visit previous compiler diagnostic", NULL},
#ifdef PARSE_HAVE_SCHEME
    {"eval-expression", "Evaluate trusted Scheme", NULL},
    {"eval-buffer", "Evaluate current trusted Scheme buffer", NULL},
#endif
    {"compile-trusted-extension", "Compile trusted C in process with explicit yes",
     "Run trusted C in process? Type yes: "},
    {"run-buffer", "Run the saved file", NULL},
    {"cancel-process", "Stop running process", NULL},
    {"directory-create", "Create directory", "New directory path: "},
    {"directory-delete-confirmed", "Permanently remove one entry using yes|PATH",
     "Permanent deletion (yes|PATH): "},
    {"directory-copy", "Copy to a new destination", "Copy SOURCE|DESTINATION: "},
    {"directory-move", "Move to a new destination", "Move SOURCE|DESTINATION: "},
    {"directory-rename", "Rename an entry", "Rename SOURCE|DESTINATION: "},
    {"directory-new-file", "Create an empty file", "New file path: "},
    {"choose-theme", "Preview palettes with arrows, Enter to apply, Esc to cancel", NULL},
    {"goto-matching-bracket", "Jump between paired brackets", NULL},
    {"select-bracket-pair", "Select the bracket pair and contents", NULL},
    {"customize", "Edit appearance and line numbers", NULL},
    {"save-settings", "Save preferences to TOML", NULL},
    {"package-plan", "Preview package dependencies", "INDEX.toml|PACKAGE: "},
#ifdef PARSE_HAVE_PACKAGE_TOOL
    {"package-install", "Install a package", "Package name: "},
    {"package-remove", "Remove an installed package", "Package name: "},
    {"package-show", "Inspect installed source", "Package name: "},
    {"package-activate", "Run reviewed Scheme with explicit yes",
     "Run reviewed package? Type yes: "},
    {"package-list", "List installed packages", NULL},
    {"package-update", "Update packages", NULL},
    {"package-rollback", "Restore previous package generation", NULL},
#endif
};
typedef struct {
    const char *name, *target;
} Alias;
static const Alias aliases[] = {{"help", "describe-bindings"},
                                {"copy", "copy-region"},
                                {"cut", "cut-region"},
                                {"yank", "paste"},
                                {"kill-region", "cut-region"},
                                {"kill-ring-save", "copy-region"},
                                {"open", "find-file"},
                                {"open-file", "find-file"},
                                {"save-file", "save-buffer"},
                                {"switch-to-buffer", "select-buffer"},
                                {"go-to-line", "goto-line"},
                                {"new-file", "new-buffer"},
                                {"save", "save-buffer"},
                                {"write-file", "save-as"},
                                {"close", "kill-buffer"},
                                {"find", "search"},
                                {"isearch-forward", "search"},
                                {"search-backward", "find-previous"},
                                {"replace-string", "replace-all"},
                                {"next-buffer", "switch-buffer"},
                                {"keyboard-quit", "cancel"},
                                {"dired", "open-directory"},
                                {"text-scale-increase", "zoom-in"},
                                {"text-scale-decrease", "zoom-out"},
                                {"reset-zoom", "zoom-reset"},
                                {"undo-redo", "redo"},
                                {"execute-extended-command", "execute-command"},
                                {"save-buffers-kill-terminal", "quit"}};
static const char *canonical(Gui *g, const char *cmd) {
    for (size_t i = 0; i < sizeof aliases / sizeof *aliases; i++)
        if (!strcmp(aliases[i].name, cmd)) {
            for (size_t j = 0; j < g->e->commands.len; j++) {
                ParseCommand *entry = parse_vector_at(&g->e->commands, j);
                if (!strcmp(entry->name, cmd))
                    return cmd;
            }
            return aliases[i].target;
        }
    return cmd;
}
static const GuiCommand *gui_command(const char *name) {
    for (size_t i = 0; i < sizeof extra / sizeof *extra; i++)
        if (!strcmp(extra[i].name, name))
            return &extra[i];
    return NULL;
}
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
static bool variable_prompt(const Gui *g) {
    return g->prompt == PROMPT_VARIABLE ||
           (g->prompt == PROMPT_ARGUMENT && !strcmp(g->argument_command, "set-variable"));
}
static bool name_prompt(const Gui *g) {
    return g->prompt == PROMPT_THEME || g->prompt == PROMPT_COMMAND ||
           g->prompt == PROMPT_FUNCTION || variable_prompt(g);
}
static const char *trim_left(const char *s) { return s ? s + strspn(s, " \t") : ""; }
static size_t matching_names(Gui *g, const char *filter, const char **out, size_t cap) {
    static const char *const variables[] = {
        "auto-indent",  "indent-width",     "theme",        "font-size",        "line-numbers",
        "mode",         "keymap",           "search-regex", "case-fold-search", "color-background",
        "color-panel",  "color-foreground", "color-muted",  "color-accent",     "color-selection",
        "color-number", "color-string"};
    g->total_matches = 0;
    if (!cap || strpbrk(filter, " \t"))
        return 0;
    size_t n = 0, len = strlen(filter);
    size_t registered = g->e->commands.len, gui_count = SDL_arraysize(extra);
    bool vars = variable_prompt(g);
    size_t total = g->prompt == PROMPT_THEME ? parse_theme_count
                   : vars                    ? SDL_arraysize(variables)
                                             : registered + gui_count + SDL_arraysize(aliases);
    /* Keep longer commands reachable even for exact aliases like "save". */
    for (int pass = 0; pass < 4; pass++) {
        for (size_t i = 0; i < total; i++) {
            const char *name =
                g->prompt == PROMPT_THEME ? parse_themes[i].name
                : vars                    ? variables[i]
                : i < registered ? ((ParseCommand *)parse_vector_at(&g->e->commands, i))->name
                : i < registered + gui_count ? extra[i - registered].name
                                             : aliases[i - registered - gui_count].name;
            int rank = !strcmp(name, filter)                 ? 0
                       : !SDL_strcasecmp(name, filter)       ? 1
                       : !SDL_strncasecmp(name, filter, len) ? 2
                                                             : 3;
            if (rank != pass || (rank == 3 && !matches(name, filter)))
                continue;
            if (g->total_matches++ >= g->page_start && n < cap)
                out[n++] = name;
        }
    }
    return n;
}

static size_t candidates(Gui *g, const char **out, size_t cap) {
    return matching_names(g, trim_left(g->input.data), out, cap);
}

/* Inline arguments must never turn a typo into an unrelated fuzzy command. */
static const char *resolve_name(Gui *g, const char *name) {
    if (!name || !*name)
        return NULL;
    size_t old = g->page_start;
    g->page_start = 0;
    const char *items[2];
    size_t n = matching_names(g, name, items, 2);
    g->page_start = old;
    if (!n)
        return NULL;
    size_t len = strlen(name);
    if (!SDL_strcasecmp(items[0], name))
        return items[0];
    if (SDL_strncasecmp(items[0], name, len) || (n > 1 && !SDL_strncasecmp(items[1], name, len)))
        return NULL;
    return items[0];
}
static bool file_prompt(Gui *g) {
    return g->prompt == PROMPT_OPEN || g->prompt == PROMPT_CREATE || g->prompt == PROMPT_SAVE ||
           (g->prompt == PROMPT_ARGUMENT && (!strcmp(g->argument_command, "restore-session") ||
                                             !strcmp(g->argument_command, "save-session") ||
                                             !strcmp(g->argument_command, "save-settings") ||
                                             !strcmp(g->argument_command, "compile-buffer") ||
                                             !strcmp(g->argument_command, "directory-create") ||
                                             !strcmp(g->argument_command, "directory-new-file")));
}
static void reset_choices(Gui *g) {
    g->name_completed = false;
    path_clear(&g->paths);
    g->hint = NULL;
    g->candidate = 0;
    g->page_start = 0;
}
/* Space joins command words. Once a complete name has no longer dashed
   form, Space starts its argument. Tab locks even a short alias such as "find". */
static void command_space(Gui *g, bool literal) {
    const char *name = g->input.data;
    bool join = !literal && !g->name_completed && !g->prompt_sel.point && !g->prompt_sel.anchor &&
                g->input.len && !strpbrk(name, " \t");
    bool exact = false;
    if (join) {
        const char *resolved = resolve_name(g, name);
        exact = resolved && !SDL_strcasecmp(name, resolved);
    }
    reset_choices(g);
    if (prompt_edit(&g->prompt_sel, &g->input, join ? "-" : " ", 1))
        return;
    if (exact) {
        const char *top;
        if (!candidates(g, &top, 1) || SDL_strncasecmp(top, g->input.data, g->input.len))
            g->input.data[g->input.len - 1] = ' ';
    }
    g->redraw = true;
}

static ParseStatus resolve_path(Gui *g, const char *input, ParseString *out) {
    ParseBuffer *b = parse_editor_view(g->e)->buffer;
    return path_resolve(out, input, parse_buffer_path(b),
                        b == g->directory.buffer ? g->directory.path.data : NULL);
}
static void file_key(Gui *g, SDL_Keycode key, bool shift) {
    PathMatches *m = &g->paths;
    size_t n = m->names.len;
    g->hint = NULL;
    if (n) {
        bool back = key == SDLK_UP || key == SDLK_PAGEUP || (key == SDLK_TAB && shift);
        size_t delta = key == SDLK_PAGEUP || key == SDLK_PAGEDOWN ? 6 : 1;
        if (key == SDLK_TAB && !shift) {
            if (path_pick(m, &g->input))
                g->hint = "Cannot complete path";
        } else {
            if (!m->picked && delta == 1)
                m->selected = back ? n - 1 : 0;
            else
                m->selected = (m->selected + (back ? n - delta % n : delta)) % n;
            m->picked = true;
        }
    } else if (key == SDLK_TAB) {
        ParseString path = {0};
        ParseStatus r = resolve_path(g, g->input.data, &path);
        if (!r)
            r = path_complete(m, &path);
        if (!r || r == PARSE_NOTFOUND || r == PARSE_CONFLICT) {
            parse_string_destroy(&g->input);
            g->input = path;
        } else
            parse_string_destroy(&path);
        if (r == PARSE_CONFLICT)
            g->hint = "Too many matches. Type more of the name.";
        else if (r == PARSE_NOTFOUND)
            g->hint = "No matches. Edit the path or use Ctrl+Backspace.";
        else if (r)
            g->hint = "Cannot read folder. Edit the path or use Ctrl+Backspace.";
    }
    g->page_start = m->selected - m->selected % 6;
    g->candidate = m->picked ? (int)(m->selected % 6) : -1;
    g->redraw = true;
}
static const char *prompt_name(Prompt p) {
    switch (p) {
    case PROMPT_COMMAND:
        return "M-x ";
    case PROMPT_THEME:
        return "Theme (Enter applies, Esc cancels): ";
    case PROMPT_CREATE:
        return "Create file: ";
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
    case PROMPT_REPLACEMENT:
        return "Replace with (blank deletes): ";
    case PROMPT_QUIT:
        return "Unsaved changes. Type yes to discard: ";
    default:
        return "";
    }
}
static const char *lookup(Gui *g, const char *seq);
static const char *shortcut(Gui *g, const char *cmd) {
    cmd = canonical(g, cmd);
    const char *best = NULL;
    for (size_t i = 0; i < g->e->bindings.len; i++) {
        ParseBinding *b = parse_vector_at(&g->e->bindings, i);
        const char *name = parse_binding_command(g->e, b);
        if (name && !strcmp(name, cmd) && (!best || strlen(b->sequence.data) < strlen(best)) &&
            lookup(g, b->sequence.data) == name)
            best = b->sequence.data;
    }
    return best;
}
static bool search_action(const char *cmd) {
    return !strcmp(cmd, "search") || !strcmp(cmd, "find-next") || !strcmp(cmd, "find-previous") ||
           !strcmp(cmd, "replace") || !strcmp(cmd, "replace-all") || !strcmp(cmd, "count-matches");
}
static bool pattern_prompt(Gui *g) {
    return g->prompt == PROMPT_SEARCH ||
           (g->prompt == PROMPT_ARGUMENT && search_action(g->argument_command));
}
static void draw(Gui *g) {
    if (!g->renderer) {
        g->renderer = SDL_CreateRenderer(g->window, "software");
        if (!g->renderer)
            g->renderer = SDL_CreateRenderer(g->window, NULL);
        if (!g->renderer)
            return;
        parse_editor_message(g->e, SDL_GetRendererName(g->renderer));
        SDL_StartTextInput(g->window);
    }
    font_refresh(g);
#ifdef PARSE_HAVE_TTF
    text_set_tab_width(&g->text, g->e->indent_width);
#endif
    int w, h;
    if (!SDL_GetRenderOutputSize(g->renderer, &w, &h) || w <= 0 || h <= 0) {
        g->redraw = false;
        return;
    }
    float fw = (float)w / (float)g->scale, fh = (float)h / (float)g->scale;
    const char *items[6];
    size_t n = name_prompt(g) ? candidates(g, items, 6) : 0;
    /* A preview never changes the stored settings, even on quit or cancellation. */
    g->paint_theme = g->e->theme;
    if (g->prompt == PROMPT_THEME && (size_t)g->candidate < n)
        g->paint_theme = parse_theme_find(items[g->candidate]);
    if (file_prompt(g)) {
        while (n < 6 && g->page_start + n < g->paths.names.len) {
            items[n] = path_choice(&g->paths, g->page_start + n);
            n++;
        }
    }
    const char *hint = g->hint;
    if (!hint && file_prompt(g) && !n)
        hint =
            g->prompt == PROMPT_OPEN
                ? "Tab completes paths    Ctrl+Backspace goes up    Ctrl+Enter creates a new file"
                : "Tab completes paths    Ctrl+Backspace goes up    Ctrl+U clears";
    if (!hint && name_prompt(g) && !n && g->input.len && !strpbrk(g->input.data, " \t"))
        hint = "No matches";
    if (hint && !n)
        items[n++] = hint;
    float mini = g->row_h * (float)(1 + n);
    color(g, col(g, 0));
    SDL_RenderClear(g->renderer);
    layout(g, 0, (SDL_FRect){0, 0, fw, fh - mini});
    fill(g, (SDL_FRect){0, fh - mini, fw, mini}, 1);
    if (g->prompt != PROMPT_NONE) {
        const char *p = g->prompt == PROMPT_ARGUMENT ? g->argument_label : prompt_name(g->prompt);
        char mode[128];
        if (pattern_prompt(g)) {
            const char *action = g->prompt == PROMPT_SEARCH ? "Find" : g->argument_command;
            snprintf(mode, sizeof mode, "%s [Alt+R %s, Alt+C %s]: ", action,
                     g->e->search.regex ? "regex" : "literal",
                     g->e->search.ignore_case ? "ignore case" : "match case");
            p = mode;
        } else if (g->prompt == PROMPT_REPLACEMENT && g->e->search.regex)
            p = "Replace with ($1 for capture, blank deletes): ";
        label(g, 4, fh - mini, p, 4);
        float x = 4 + width(g, p, strlen(p));
        size_t pos = g->input.len - g->prompt_sel.point,
               anchor = g->input.len - g->prompt_sel.anchor;
        float end = position(g, g->input.data, g->input.len, pos);
        float scroll = SDL_max(0.0f, x + end + 12 - fw);
        SDL_Rect clip = {(int)x, 0, SDL_max(1, (int)(fw - x)), (int)fh};
        SDL_SetRenderClipRect(g->renderer, &clip);
        paint_range(g, &g->input, SDL_min(pos, anchor), SDL_max(pos, anchor), x - scroll, fh - mini,
                    0);
        label(g, x - scroll, fh - mini, g->input.data, 2);
        caret(g, x + end - scroll, fh - mini);
        SDL_SetRenderClipRect(g->renderer, NULL);
        for (size_t i = 0; i < n; i++) {
            float y = fh - mini + (float)(i + 1) * g->row_h;
            if (!hint && (int)i == g->candidate)
                fill(g, (SDL_FRect){0, y, fw, g->row_h}, 5);
            label(g, 8, y, items[i], 2);
            const char *binding =
                !hint && (g->prompt == PROMPT_COMMAND || g->prompt == PROMPT_FUNCTION)
                    ? shortcut(g, items[i])
                    : NULL;
            if (!hint && g->prompt == PROMPT_THEME) {
                size_t id = parse_theme_find(items[i]);
                binding = parse_themes[id].light ? "light" : "dark";
            }
            if (binding) {
                float left = fw - 12 - width(g, binding, strlen(binding));
                if (left > 20 + width(g, items[i], strlen(items[i])))
                    label(g, left, y, binding, 4);
            }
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
    reset_choices(g);
    g->prompt_sel = (PromptSelection){0};
    g->prompt = p;
    g->history_index = -1;
    parse_string_destroy(&g->draft);
    g->page_start = 0;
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
static void job_report(Gui *g, ParseStatus r) {
    if (r == PARSE_CONFLICT && g->job.process)
        report(g, PARSE_OK, "A job is already running. Use M-x cancel-process to stop it.");
    else if ((!r || r == PARSE_IO || r == PARSE_CONFLICT) && g->job.detail[0])
        report(g, PARSE_OK, g->job.detail);
    else
        report(g, r, "Process started");
}
static void search_report(Gui *g, ParseStatus status) {
    if (status == PARSE_NOTFOUND)
        report(g, PARSE_OK, "No matches");
    else if ((status == PARSE_INVALID || status == PARSE_UNSUPPORTED) && g->e->message.len)
        report(g, PARSE_OK, NULL);
    else
        report(g, status, NULL);
}
static ParseStatus refresh_settings(Gui *g, size_t line) {
    ParseEditor *e = g->e;
    char text[640];
    int n = snprintf(text, sizeof text,
                     "Parse settings\n\n"
                     "  Line numbers       < %s >\n"
                     "  Font size          < %d >\n"
                     "  Theme              < %s >\n"
                     "  Regex search       < %s >\n"
                     "  Ignore case        < %s >\n"
                     "  Auto indent        < %s >\n"
                     "  Indent width       < %d >\n"
                     "  Shortcut profile   < %s >\n\n"
                     "Up/Down selects a row. Left/Right or Enter changes it.\n"
                     "M-x set-variable color-accent #58a6ff\n"
                     "%s\n",
                     e->numbers == PARSE_NUMBERS_OFF        ? "off"
                     : e->numbers == PARSE_NUMBERS_RELATIVE ? "relative"
                                                            : "absolute",
                     e->font_size, parse_themes[e->theme].name, e->search.regex ? "on" : "off",
                     e->search.ignore_case ? "on" : "off", e->auto_indent ? "on" : "off",
                     e->indent_width, e->desktop ? "Desktop" : "Classic",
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
    if (line < 2 || line > 9)
        line = 2;
    if (keycode == SDLK_UP || keycode == SDLK_DOWN) {
        line = 2 + (line - 2 + (keycode == SDLK_UP ? 7 : 1)) % 8;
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
    size_t old_theme = e->theme;
    bool old_auto = e->auto_indent, old_desktop = e->desktop;
    int old_indent = e->indent_width;
    bool old_regex = e->search.regex, old_case = e->search.ignore_case;
    if (line == 2)
        e->numbers = (ParseLineNumbers)(((int)e->numbers + step + 3) % 3);
    else if (line == 3) {
        int size = e->font_size + step;
        if (size >= 8 && size <= 48)
            e->font_size = size;
    } else if (line == 4)
        e->theme = (e->theme + (step < 0 ? parse_theme_count - 1 : 1)) % parse_theme_count;
    else if (line == 5)
        e->search.regex = !e->search.regex;
    else if (line == 6)
        e->search.ignore_case = !e->search.ignore_case;
    else if (line == 7)
        e->auto_indent = !e->auto_indent;
    else if (line == 8)
        e->indent_width = 1 + (e->indent_width + 7 + step) % 8;
    else
        e->desktop = !e->desktop;
    ParseStatus status = refresh_settings(g, line);
    if (status) {
        e->numbers = old_numbers;
        e->font_size = old_font;
        e->theme = old_theme;
        e->desktop = old_desktop;
        e->auto_indent = old_auto;
        e->indent_width = old_indent;
        e->search.regex = old_regex;
        e->search.ignore_case = old_case;
    }
    report(g, status, "Changed for this session. M-x save-settings to keep changes");
    return true;
}
static ParseStatus append_row(ParseString *s, const char *left, const char *right) {
    ParseStatus r = parse_string_append(s, left, strlen(left));
    if (!r)
        r = parse_string_append(s, "  ", 2);
    if (!r)
        r = parse_string_append(s, right, strlen(right));
    if (!r)
        r = parse_string_append(s, "\n", 1);
    return r;
}
static const char *lookup(Gui *g, const char *seq) {
    ParseEditor *e = g->e;
    const char *mode = parse_buffer_mode(parse_editor_view(e)->buffer);
    const char *fallback = NULL;
    for (size_t i = 0; i < e->bindings.len; i++) {
        ParseBinding *b = parse_vector_at(&e->bindings, i);
        if (strcmp(seq, b->sequence.data))
            continue;
        if (b->mode.len && !strcmp(mode, b->mode.data))
            return parse_binding_command(e, b);
        if (!b->mode.len)
            fallback = parse_binding_command(e, b);
    }
    return fallback;
}
static void help_buffer(Gui *g, const char *cmd) {
    ParseString s = {0};
    ParseEditor *e = g->e;
    ParseBuffer *origin = parse_editor_view(e)->buffer;
    bool buffers = !strcmp(cmd, "list-buffers");
    ParseVector ids = {0};
    parse_vector_init(&ids, sizeof(uint64_t));
    bool keys = !strcmp(cmd, "describe-bindings");
    ParseStatus r = append_row(&s,
                               buffers ? "Buffers"
                               : keys  ? (e->desktop ? "Desktop shortcuts" : "Classic shortcuts")
                                       : "Commands",
                               buffers ? "Up/Down selects, Enter visits, Esc returns"
                                       : "C = Ctrl    M = Alt    S = Shift    Esc cancels");
    if (!r && keys)
        r = append_row(&s, "M-x desktop-keymap / classic-keymap",
                       "Switch shortcuts. M-x list-commands for all commands.");
    if (!r && keys)
        r = append_row(&s, "Ctrl + Plus / Minus / 0 / Wheel", "Zoom in / out / reset / zoom");
    if (!r && keys)
        r = append_row(&s, "Shift + movement", "Extend selection");
    if (!r && keys)
        r = append_row(&s, "Esc", "Cancel command or selection");
    for (size_t i = 0; !r && i < (buffers ? e->buffers.len
                                  : keys  ? e->bindings.len
                                          : e->commands.len);
         i++) {
        if (buffers) {
            ParseBuffer *b = *(ParseBuffer **)parse_vector_at(&e->buffers, i);
            if (b == g->listing)
                continue;
            uint64_t id = parse_buffer_id(b);
            r = parse_vector_push(&ids, &id);
            if (r)
                break;
            char index[48];
            snprintf(index, sizeof index, "%c%zu%s", parse_editor_view(e)->buffer == b ? '>' : ' ',
                     i + 1, parse_buffer_dirty(b) ? " *" : "");
            const char *name = parse_buffer_name(b);
            size_t start = s.len;
            r = append_row(&s, index, *name ? name : "*scratch*");
            /* Unix filenames may contain newlines. Keep exactly one row per ID. */
            if (!r)
                for (size_t j = start; j + 1 < s.len; j++)
                    if (s.data[j] == '\n' || s.data[j] == '\r')
                        s.data[j] = '?';
        } else if (keys) {
            ParseBinding *b = parse_vector_at(&e->bindings, i);
            const char *name = parse_binding_command(e, b);
            if (name && lookup(g, b->sequence.data) == name)
                r = append_row(&s, b->sequence.data, name);
        } else {
            ParseCommand *c = parse_vector_at(&e->commands, i);
            r = append_row(&s, c->name, c->doc);
        }
    }
    if (!keys && !buffers)
        for (size_t i = 0; !r && i < sizeof extra / sizeof *extra; i++)
            r = append_row(&s, extra[i].name, extra[i].doc);
    if (!keys && !buffers)
        for (size_t i = 0; !r && i < sizeof aliases / sizeof *aliases; i++)
            r = append_row(&s, aliases[i].name, aliases[i].target);
    if (!r)
        r = parse_editor_output(e, buffers ? &g->listing : &g->help,
                                buffers ? "*buffers*" : "*help*", s.data, s.len);
    if (!r && buffers) {
        parse_vector_destroy(&g->listing_ids);
        g->listing_ids = ids;
        ids = (ParseVector){0};
        ParseView *view = parse_editor_view(e);
        view->mark = view->cursor = parse_buffer_line_start(view->buffer, 1);
        view->selecting = false;
    }
    parse_vector_destroy(&ids);
    if (!r && origin != g->help && origin != g->listing)
        g->return_buffer = parse_buffer_id(origin);
    parse_string_destroy(&s);
    report(g, r, "Esc returns to your document");
}
static void clipboard(Gui *g, const char *cmd) {
    ParseView *v = parse_editor_view(g->e);
    ParseBuffer *b = v->buffer;
    if (!strcmp(cmd, "paste")) {
        char *s = SDL_GetClipboardText();
        if (s && *s)
            report(g, parse_editor_paste(g->e, s), NULL);
        else
            report(g, PARSE_OK, "Clipboard is empty");
        SDL_free(s);
        return;
    }
    size_t a = SDL_min(v->cursor, v->mark), z = SDL_max(v->cursor, v->mark);
    if (!strcmp(cmd, "kill-line")) {
        a = v->cursor;
        z = parse_buffer_line_end(b, parse_buffer_line_at(b, a));
        if (z <= a)
            z = parse_buffer_next(b, a);
    } else if (!v->selecting || a == z) {
        report(g, PARSE_OK, "Select text first");
        return;
    }
    if (z <= a)
        return;
    bool cut = strcmp(cmd, "copy-region") != 0;
    if (cut && parse_buffer_generated(b)) {
        report(g, PARSE_OK, "Read-only buffer");
        return;
    }
    ParseString s = {0};
    ParseStatus r = parse_buffer_copy(b, a, z - a, &s);
    if (!r && !SDL_SetClipboardText(s.data))
        r = PARSE_IO;
    if (!r && cut) {
        r = parse_editor_replace(g->e, a, z - a, "", 0);
        if (!r)
            v->selecting = false;
    }
    parse_string_destroy(&s);
    report(g, r, cut ? "Cut" : "Copied");
}
static const char *argument_prompt(Gui *g, const char *cmd) {
    if (!strcmp(cmd, "save-session"))
        return "Save session to file: ";
    if (!strcmp(cmd, "restore-session"))
        return "Restore session from file: ";
    if (!strcmp(cmd, "count-matches"))
        return "Count matches: ";
    if (!strcmp(cmd, "goto-line"))
        return "Go to line or line:column: ";
    if (!strcmp(cmd, "select-buffer"))
        return "Buffer number or name: ";
    if (!strcmp(cmd, "insert-text"))
        return "Insert text: ";
    if (!strcmp(cmd, "replace") || !strcmp(cmd, "replace-all"))
        return "Find text: ";
    if (!strcmp(cmd, "save-settings") && !g->e->portable_settings.len)
        return "Settings path: ";
    if ((!strcmp(cmd, "find-previous") || !strcmp(cmd, "find-next")) && !g->e->query.len)
        return "Find text: ";
    const GuiCommand *meta = gui_command(cmd);
    return meta ? meta->prompt : NULL;
}
static const char brackets[] = "()[]{}";
static bool bracket_at(const ParseBuffer *b, size_t pos) {
    return pos < parse_buffer_size(b) && strchr(brackets, parse_buffer_byte(b, pos));
}
/* Plain text has no language-specific comments or quoting rules. */
static ParseStatus plain_bracket(const ParseBuffer *b, size_t pos, size_t *mate) {
    char stack[1024];
    size_t depth = 0;
    bool back = strchr(")]}", parse_buffer_byte(b, pos)) != NULL;
    for (size_t scanned = 0; scanned < 8 * 1024 * 1024; ++scanned) {
        char c = parse_buffer_byte(b, pos);
        const char *symbol = strchr(brackets, c);
        if (symbol) {
            size_t i = (size_t)(symbol - brackets);
            if ((i % 2 != 0) == back) {
                if (depth == sizeof stack)
                    return PARSE_UNSUPPORTED;
                stack[depth++] = brackets[i ^ 1u];
            } else if (!depth || stack[--depth] != c)
                return PARSE_NOTFOUND;
            else if (!depth) {
                *mate = pos;
                return PARSE_OK;
            }
        }
        if (back ? !pos : pos + 1 == parse_buffer_size(b))
            return PARSE_NOTFOUND;
        pos = back ? pos - 1 : pos + 1;
    }
    return PARSE_UNSUPPORTED;
}
static void bracket_command(Gui *g, bool select) {
    ParseView *v = parse_editor_view(g->e);
    ParseBuffer *b = v->buffer;
    size_t pos = v->cursor, mate = 0;
    if (!bracket_at(b, pos) && pos)
        --pos;
    if (!bracket_at(b, pos)) {
        report(g, PARSE_OK, "Place the cursor on or just after a bracket.");
        return;
    }
    ParseStatus r;
#ifdef PARSE_HAVE_SYNTAX
    if (parse_syntax_supported(parse_buffer_mode(b))) {
        ParseSyntax *syntax;
        r = parse_editor_syntax(g->e, b, &syntax);
        if (!r)
            r = parse_syntax_bracket(syntax, pos, &mate);
    } else
#endif
        r = plain_bracket(b, pos, &mate);
    if (r) {
        if (r == PARSE_NOTFOUND)
            report(g, PARSE_OK, "No matching bracket found");
        else
            report(g, r, NULL);
        return;
    }
    v->goal_set = false;
    v->selecting = select;
    v->cursor = select ? parse_buffer_snap(b, SDL_max(pos, mate) + 1, true)
                       : parse_buffer_snap(b, mate, false);
    v->mark = select ? parse_buffer_snap(b, SDL_min(pos, mate), false) : v->cursor;
    report(g, PARSE_OK, "");
}
static ParseStatus browse_directory(Gui *g, const char *path) {
    ParseBuffer *origin = parse_editor_view(g->e)->buffer;
    uint64_t id = origin == g->directory.buffer ? g->directory_origin : parse_buffer_id(origin);
    ParseStatus r = parse_directory_open(&g->directory, g->e, path);
    if (!r)
        g->directory_origin = id;
    return r;
}
static void run(Gui *g, const char *cmd, const char *arg) {
    if (!cmd)
        return;
    g->redraw = true;
    g->follow = true;
    cmd = parse_search_mode(g->e, canonical(g, cmd));
    const char *prompt = argument_prompt(g, cmd);
    if (prompt && (!arg || !*arg)) {
        g->argument_label = prompt;
        /* The previous prompt owns cmd for inline arguments. */
        if (cmd != g->argument_command)
            snprintf(g->argument_command, sizeof g->argument_command, "%s", cmd);
        begin_prompt(g, PROMPT_ARGUMENT);
        return;
    }
    if (!strcmp(cmd, "list-commands") || !strcmp(cmd, "describe-bindings") ||
        !strcmp(cmd, "list-buffers")) {
        help_buffer(g, cmd);
        return;
    }
    if (!strcmp(cmd, "describe-key")) {
        const char *name = lookup(g, arg);
        report(g, PARSE_OK, name ? name : "Unbound key");
        return;
    }
    if (!strcmp(cmd, "toggle-fullscreen")) {
        bool on = (SDL_GetWindowFlags(g->window) & SDL_WINDOW_FULLSCREEN) != 0;
        report(g, SDL_SetWindowFullscreen(g->window, !on) ? PARSE_OK : PARSE_IO, NULL);
        return;
    }
    if (!strcmp(cmd, "page-up") || !strcmp(cmd, "page-down")) {
        int count = (int)(g->rects[g->e->active].h / g->row_h) - 2;
        if (count < 1)
            count = 1;
        int dir = !strcmp(cmd, "page-up") ? -1 : 1;
        for (int i = 0; i < count; i++)
            parse_editor_line_move(g->e, dir);
        return;
    }
    if (!strcmp(cmd, "cancel"))
        parse_editor_message(g->e, "");
    if (!strcmp(cmd, "goto-matching-bracket") || !strcmp(cmd, "select-bracket-pair")) {
        bracket_command(g, !strcmp(cmd, "select-bracket-pair"));
        return;
    }
    if (!strcmp(cmd, "choose-theme")) {
        if (arg && *arg)
            report(g, parse_editor_option(g->e, "theme", arg), arg);
        else {
            begin_prompt(g, PROMPT_THEME);
            g->page_start = g->e->theme - g->e->theme % 6;
            g->candidate = (int)(g->e->theme % 6);
        }
        return;
    }
    if (!strcmp(cmd, "execute-command")) {
        begin_prompt(g, PROMPT_COMMAND);
        return;
    }
    bool creating = !strcmp(cmd, "create-file");
    if (creating && (!arg || !*arg)) {
        begin_prompt(g, PROMPT_CREATE);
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
    if (arg && *arg &&
        (creating || !strcmp(cmd, "find-file") || !strcmp(cmd, "save-as") ||
         !strcmp(cmd, "save-buffer") || !strcmp(cmd, "open-directory"))) {
        ParseString path = {0};
        ParseStatus r = resolve_path(g, arg, &path);
        bool opening = !strcmp(cmd, "find-file") || !strcmp(cmd, "open-directory");
        SDL_PathInfo info;
        if (!r && opening) {
            if (!strcmp(cmd, "open-directory") ||
                (SDL_GetPathInfo(path.data, &info) && info.type == SDL_PATHTYPE_DIRECTORY))
                r = browse_directory(g, path.data);
            else
                r = parse_editor_command(g->e, "find-file", path.data);
        } else if (!r)
            r = parse_editor_command(g->e, creating ? "create-file" : "save-buffer", path.data);
        if (r) {
            begin_prompt(g, creating ? PROMPT_CREATE : opening ? PROMPT_OPEN : PROMPT_SAVE);
            if (path.data) {
                g->input = path;
                path = (ParseString){0};
            } else
                parse_string_set(&g->input, arg, strlen(arg));
            g->hint =
                opening ? "Cannot open. Check the path, or use Ctrl+Enter to create a new file."
                : r == PARSE_CONFLICT ? "File changed or already exists. Choose a new name."
                                      : "Cannot save here. Check the name and folder permissions.";
        }
        parse_string_destroy(&path);
        return;
    }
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
        arg = trim_left(arg);
        const char *space = strpbrk(arg, " \t");
        if (space && *trim_left(space + 1)) {
            ParseString key = {0};
            if (!parse_string_append(&key, arg, (size_t)(space - arg)))
                report(g, parse_editor_option(g->e, key.data, trim_left(space + 1)),
                       "Variable set");
            parse_string_destroy(&key);
            return;
        }
        begin_prompt(g, PROMPT_ARGUMENT);
        snprintf(g->argument_command, sizeof g->argument_command, "set-variable");
        g->argument_label = "Variable and value: ";
        parse_string_set(&g->input, arg, strcspn(arg, " \t"));
        parse_string_append(&g->input, " ", 1);
        g->hint = "Type a value, for example theme light or font-size 18.";
        return;
    }
    if (!strcmp(cmd, "copy-region") || !strcmp(cmd, "cut-region") || !strcmp(cmd, "kill-line") ||
        !strcmp(cmd, "paste")) {
        clipboard(g, cmd);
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
        arg = canonical(g, arg);
        for (size_t i = 0; i < g->e->commands.len; i++) {
            ParseCommand *c = parse_vector_at(&g->e->commands, i);
            if (!strcmp(c->name, arg)) {
                parse_editor_message(g->e, c->doc);
                return;
            }
        }
        const GuiCommand *found = gui_command(arg);
        report(g, found ? PARSE_OK : PARSE_NOTFOUND, found ? found->doc : NULL);
        return;
    }
    if (!strcmp(cmd, "describe-variable")) {
        ParseString value = {0};
        ParseStatus r = parse_editor_get_option(g->e, arg, &value);
        if (!r) {
            char description[128];
            snprintf(description, sizeof description, "%s: %s", arg,
                     !strcmp(arg, "keymap") && !g->e->desktop ? "classic" : value.data);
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
            r = parse_editor_output(g->e, &g->plan, "*package-plan*", plan.data, plan.len);
        parse_string_destroy(&path);
        parse_string_destroy(&plan);
        report(g, r, "Plan only — packages not installed");
        return;
    }
    if (!strcmp(cmd, "save-settings")) {
        report(g, parse_config_save(g->e, arg), "Settings saved");
        return;
    }
    if ((!strcmp(cmd, "kill-buffer") || !strcmp(cmd, "quit-window")) &&
        parse_buffer_generated(parse_editor_view(g->e)->buffer)) {
        ParseBuffer *here = parse_editor_view(g->e)->buffer;
        uint64_t origin = here == g->settings                       ? g->settings_origin
                          : here == g->directory.buffer             ? g->directory_origin
                          : (here == g->help || here == g->listing) ? g->return_buffer
                                                                    : 0;
        if (origin) {
            for (size_t i = 0; i < g->e->buffers.len; i++) {
                ParseBuffer *item = *(ParseBuffer **)parse_vector_at(&g->e->buffers, i);
                if (parse_buffer_id(item) == origin) {
                    report(g, parse_editor_switch(g->e, i), "");
                    return;
                }
            }
        }
        report(g, parse_editor_command(g->e, "previous-buffer", NULL), NULL);
        return;
    }
    if (!strcmp(cmd, "quit-window")) {
        if (g->e->view_count > 1)
            report(g, parse_editor_close_view(g->e), NULL);
        else
            parse_editor_message(g->e, "Only one pane. Use kill-buffer to close a file.");
        return;
    }
    if (!strcmp(cmd, "customize")) {
        ParseBuffer *origin = parse_editor_view(g->e)->buffer;
        uint64_t id = origin == g->settings ? g->settings_origin : parse_buffer_id(origin);
        ParseStatus r = refresh_settings(g, 2);
        if (!r)
            g->settings_origin = id;
        report(g, r, "Use Up/Down to select a setting, Left/Right to change it");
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
            r = browse_directory(g, path.data);
        parse_string_destroy(&path);
        report(g, r, NULL);
        return;
    }
    if (!strcmp(cmd, "open-directory")) {
        report(g, browse_directory(g, arg && *arg ? arg : "."), NULL);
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
        job_report(g, parse_job_start_command(&g->job, arg));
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
        bool compile = !strcmp(cmd, "compile-buffer");
        const char *mode = parse_buffer_mode(b);
        if (compile || !strcmp(mode, "c")) {
            if (compile && (!arg || !*arg)) {
                report(g, PARSE_OK, "Choose an output filename for compile-buffer.");
                return;
            }
            ParseString out = {0};
            if (compile && resolve_path(g, arg, &out))
                report(g, PARSE_OK, "Cannot resolve output path. Choose a writable directory.");
            else
                job_report(g, parse_job_c(&g->job, path, out.data, SDL_getenv("PARSE_CC"),
                                          SDL_getenv("PARSE_TCC")));
            parse_string_destroy(&out);
            return;
        }
        if (!strcmp(mode, "scheme")) {
            run(g, "eval-buffer", NULL);
            return;
        }
        const char *runner = !strcmp(mode, "python")       ? "python3"
                             : !strcmp(mode, "lua")        ? "lua"
                             : !strcmp(mode, "javascript") ? "node"
                             : !strcmp(mode, "shell")      ? "sh"
                                                           : NULL;
        if (!runner) {
            report(g, PARSE_OK, "No runner for this mode. Use M-x mode or run-command.");
            return;
        }
        const char *args[] = {runner, "--", path, NULL};
        job_report(g, parse_job_start(&g->job, args));
        return;
    }
    bool quitting = !strcmp(cmd, "quit");
    ParseStatus r = parse_editor_command(g->e, cmd, arg);
    if (search_action(cmd))
        search_report(g, r);
    else if (r == PARSE_NOTFOUND && strstr(cmd, "syntax-error"))
        parse_editor_message(g->e, "No parser errors in this buffer");
    else if (r == PARSE_NOTFOUND && strstr(cmd, "definition"))
        parse_editor_message(g->e, "No matching definition or structural entry");
    else if (r == PARSE_UNSUPPORTED && (strstr(cmd, "syntax") || strstr(cmd, "definition")))
        parse_editor_message(g->e, "Choose a supported mode and a file up to 8 MiB.");
    else if (r == PARSE_NOTFOUND && !strcmp(cmd, "reopen-closed-file"))
        parse_editor_message(g->e, "No closed file available, or the file has moved.");
    else if (r && !strcmp(cmd, "goto-line"))
        parse_editor_message(g->e, "Enter a valid line or line:column. Both start at 1.");
    else if (r && (!strcmp(cmd, "select-buffer") || !strcmp(cmd, "switch-buffer")))
        parse_editor_message(g->e,
                             "Use a buffer number, unique filename or path. F2 lists buffers.");
    else if (r &&
             (!strcmp(cmd, "normalize-nfc") || !strcmp(cmd, "normalize-nfd") ||
              !strcmp(cmd, "upcase-region") || !strcmp(cmd, "downcase-region")) &&
             r == PARSE_INVALID)
        parse_editor_message(g->e, "Select text first with Shift+Arrow or select-all.");
    else if (r == PARSE_CONFLICT &&
             (!strcmp(cmd, "restore-session") || !strcmp(cmd, "save-session")))
        report(g, PARSE_OK,
               "Session blocked. Save changes first and choose a dedicated session file.");
    else if (r == PARSE_CONFLICT && quitting)
        begin_prompt(g, PROMPT_QUIT);
    else if (r == PARSE_CONFLICT && !strcmp(cmd, "save-buffer"))
        report(g, PARSE_OK,
               "File changed, missing or already exists. Use M-x save-as with a new name.");
    else if (r == PARSE_CONFLICT && (!strcmp(cmd, "kill-buffer") || !strcmp(cmd, "revert-buffer")))
        report(g, PARSE_OK, "Save or undo changes first.");
    else
        report(g, r, NULL);
}
static const char *inline_file_command(Gui *g, const char **rest) {
    if (g->prompt != PROMPT_COMMAND || !g->input.len)
        return NULL;
    char *name = g->input.data + strspn(g->input.data, " \t");
    char *split = strpbrk(name, " \t");
    if (!split)
        return NULL;
    char c = *split;
    *split = 0;
    const char *command = resolve_name(g, name);
    *split = c;
    if (!command)
        return NULL;
    command = canonical(g, command);
    *rest = trim_left(split + 1);
    return !strcmp(command, "find-file") || !strcmp(command, "create-file") ||
                   !strcmp(command, "save-as") || !strcmp(command, "save-buffer")
               ? command
               : NULL;
}
static void submit(Gui *g) {
    Prompt p = g->prompt;
    g->prompt_sel = (PromptSelection){0};
    if (file_prompt(g) && g->paths.picked && path_pick(&g->paths, &g->input)) {
        g->hint = "Cannot complete path";
        return;
    }
    const char *choice = NULL;
    if (name_prompt(g) && (p != PROMPT_ARGUMENT || g->input.len)) {
        const char *items[6];
        size_t n = candidates(g, items, 6);
        if (p == PROMPT_THEME && !n) {
            g->hint = "No matching palette. Ctrl+U clears the filter.";
            return;
        }
        if (n && (p == PROMPT_THEME || g->input.len || g->page_start || g->candidate))
            choice =
                items[g->candidate >= 0 && (size_t)g->candidate < n ? (size_t)g->candidate : 0];
    }
    parse_string_destroy(&g->draft);
    ParseString s = g->input;
    g->input = (ParseString){0};
    reset_choices(g);
    g->redraw = true;
    const char *arg = s.data ? s.data : "";
    if (p == PROMPT_COMMAND && *trim_left(arg)) {
        char *name = s.data + strspn(s.data, " \t");
        char *space = strpbrk(name, " \t");
        if (space) {
            char separator = *space;
            *space = 0;
            choice = resolve_name(g, name);
            *space = separator;
        }
        if (!choice) {
            g->input = s;
            g->hint = "Unknown or ambiguous command. Ctrl+U clears. Esc then F1 shows bindings.";
            return;
        }
        g->prompt = PROMPT_NONE;
        const char *value = space ? space + 1 : NULL;
        if (value && strcmp(choice, "insert-text"))
            value = trim_left(value);
        run(g, choice, value && *value ? value : NULL);
        parse_string_destroy(&s);
        return;
    }
    if (p == PROMPT_ARGUMENT && file_prompt(g) && *arg) {
        ParseString path = {0};
        if (resolve_path(g, arg, &path)) {
            g->input = s;
            g->hint = "Cannot resolve this path.";
            return;
        }
        parse_string_destroy(&s);
        s = path;
        arg = s.data;
    }
    g->prompt = PROMPT_NONE;
    switch (p) {
    case PROMPT_COMMAND:
        if (choice && !*arg)
            run(g, choice, NULL);
        break;
    case PROMPT_THEME:
        if (choice)
            run(g, "choose-theme", choice);
        break;
    case PROMPT_CREATE:
        if (*arg)
            run(g, "create-file", arg);
        break;
    case PROMPT_OPEN:
        if (*arg)
            run(g, "find-file", arg);
        break;
    case PROMPT_SAVE:
        if (*arg)
            run(g, "save-buffer", arg);
        break;
    case PROMPT_SEARCH:
        if (*arg || g->e->query.len)
            run(g, *arg ? "search" : "find-next", arg);
        break;
    case PROMPT_EVAL:
        run(g, "eval-expression", arg);
        break;
    case PROMPT_FUNCTION:
        run(g, "describe-function", choice ? choice : arg);
        break;
    case PROMPT_VARIABLE:
        run(g, "describe-variable", choice ? choice : arg);
        break;
    case PROMPT_ARGUMENT:
        if (!*arg)
            break;
        if (!strcmp(g->argument_command, "replace") ||
            !strcmp(g->argument_command, "replace-all")) {
            parse_string_destroy(&g->replacement);
            g->replacement = s;
            s = (ParseString){0};
            begin_prompt(g, PROMPT_REPLACEMENT);
        } else
            run(g, g->argument_command, choice ? choice : arg);
        break;
    case PROMPT_REPLACEMENT: {
        ParseStatus status =
            parse_replace_matches(g->e, g->replacement.data, g->replacement.len, arg,
                                  !strcmp(g->argument_command, "replace-all"));
        parse_string_destroy(&g->replacement);
        search_report(g, status);
        break;
    }
    case PROMPT_QUIT:
        if (!strcmp(arg, "yes"))
            g->e->quit_requested = true;
        break;
    default:
        break;
    }
    parse_string_destroy(&s);
}
static void history_move(Gui *g, int step) {
    int index = g->history_index + step;
    if (index < -1 || index >= PARSE_QUERY_HISTORY)
        return;
    ParseString *q = index < 0    ? &g->draft
                     : index == 0 ? &g->e->query
                                  : &g->e->search.previous[index - 1];
    if (index >= 0 && !q->len)
        return;
    ParseString copy = {0};
    if (parse_string_set(&copy, q->data, q->len))
        return;
    if (g->history_index < 0) {
        parse_string_destroy(&g->draft);
        g->draft = g->input;
    } else
        parse_string_destroy(&g->input);
    g->input = copy;
    g->prompt_sel = (PromptSelection){0};
    g->history_index = index;
    g->redraw = true;
}
static void edit_prompt(Gui *g, const char *text, size_t len) {
    reset_choices(g);
    if (prompt_edit(&g->prompt_sel, &g->input, text, len))
        g->hint = "Unable to edit the prompt";
    g->redraw = true;
}

static bool prompt_key(Gui *g, SDL_Keycode c, bool ctrl, bool shift) {
    PromptSelection *sel = &g->prompt_sel;
    ParseString *input = &g->input;
    if (c == SDLK_LEFT || c == SDLK_RIGHT || c == SDLK_HOME || c == SDLK_END) {
        int dir = c == SDLK_LEFT ? -1 : c == SDLK_RIGHT ? 1 : c == SDLK_HOME ? -2 : 2;
        prompt_move(sel, input, dir, ctrl, shift);
    } else if (ctrl && c == SDLK_A) {
        sel->point = 0;
        sel->anchor = input->len;
    } else if (ctrl && (c == SDLK_C || c == SDLK_X)) {
        if (sel->point != sel->anchor) {
            size_t a = input->len - SDL_max(sel->point, sel->anchor),
                   z = input->len - SDL_min(sel->point, sel->anchor);
            char keep = input->data[z];
            input->data[z] = 0;
            bool ok = SDL_SetClipboardText(input->data + a);
            input->data[z] = keep;
            if (ok && c == SDLK_X)
                edit_prompt(g, "", 0);
        }
    } else if (ctrl && c == SDLK_V) {
        char *s = SDL_GetClipboardText();
        if (s) {
            size_t n = strcspn(s, "\r\n");
            if (n)
                edit_prompt(g, s, n);
            SDL_free(s);
        }
    } else if (ctrl && c == SDLK_U) {
        reset_choices(g);
        *sel = (PromptSelection){0};
        parse_string_destroy(input);
    } else if (c == SDLK_BACKSPACE || c == SDLK_DELETE) {
        if (ctrl && c == SDLK_BACKSPACE && file_prompt(g) && !sel->point && !sel->anchor) {
            reset_choices(g);
            if (!input->len)
                resolve_path(g, "", input);
            path_parent(input);
        } else {
            if (sel->point == sel->anchor)
                prompt_move(sel, input, c == SDLK_BACKSPACE ? -1 : 1, ctrl, true);
            if (sel->point != sel->anchor)
                edit_prompt(g, "", 0);
        }
    } else
        return false;
    g->redraw = true;
    return true;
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
    if (c == SDLK_LCTRL || c == SDLK_RCTRL || c == SDLK_LSHIFT || c == SDLK_RSHIFT ||
        c == SDLK_LALT || c == SDLK_RALT || c == SDLK_LGUI || c == SDLK_RGUI)
        return;
    if (c == SDLK_ESCAPE ||
        (ctrl && c == SDLK_G && (g->prompt != PROMPT_NONE || g->e->pending_keys.len))) {
        ParseBuffer *here = parse_editor_view(g->e)->buffer;
        if (g->prompt == PROMPT_NONE && !g->e->pending_keys.len &&
            (here == g->help || here == g->listing || here == g->settings ||
             here == g->directory.buffer)) {
            run(g, "quit-window", NULL);
            return;
        }
        parse_string_destroy(&g->replacement);
        reset_choices(g);
        g->prompt = PROMPT_NONE;
        parse_string_destroy(&g->draft);
        parse_string_destroy(&g->input);
        run(g, "cancel", NULL);
        return;
    }
    if (g->prompt != PROMPT_NONE) {
        if (pattern_prompt(g)) {
            if (alt && !ctrl && !shift && (c == SDLK_C || c == SDLK_R)) {
                if (!k->repeat)
                    run(g, c == SDLK_C ? "toggle-case-fold" : "toggle-regex", NULL);
                return;
            }
            if (!alt && !ctrl && (c == SDLK_UP || c == SDLK_DOWN)) {
                history_move(g, c == SDLK_UP ? 1 : -1);
                return;
            }
        }
        if (c == SDLK_RETURN || c == SDLK_KP_ENTER) {
            if (ctrl && g->prompt == PROMPT_OPEN)
                g->prompt = PROMPT_CREATE;
            submit(g);
            return;
        }
        if (!alt && prompt_key(g, c, ctrl, shift))
            return;
        if (c == SDLK_TAB || c == SDLK_UP || c == SDLK_DOWN || c == SDLK_PAGEUP ||
            c == SDLK_PAGEDOWN)
            g->prompt_sel = (PromptSelection){0};
        if (c == SDLK_SPACE && !ctrl && !alt && g->prompt == PROMPT_COMMAND) {
            command_space(g, shift);
            /* Most backends also send the corresponding text event. */
            strcpy(g->suppress, " ");
            return;
        }
        if (c == SDLK_TAB && g->prompt == PROMPT_COMMAND) {
            const char *suffix = NULL;
            const char *cmd = inline_file_command(g, &suffix);
            if (cmd) {
                ParseString path = {0};
                if (parse_string_append(&path, suffix, strlen(suffix)))
                    return;
                begin_prompt(g, !strcmp(cmd, "create-file") ? PROMPT_CREATE
                                : !strcmp(cmd, "find-file") ? PROMPT_OPEN
                                                            : PROMPT_SAVE);
                g->input = path;
            }
        }
        if (file_prompt(g) && (c == SDLK_TAB || c == SDLK_UP || c == SDLK_DOWN ||
                               c == SDLK_PAGEUP || c == SDLK_PAGEDOWN)) {
            file_key(g, c, shift);
            return;
        }
        if (name_prompt(g)) {
            const char *items[6];
            size_t n = candidates(g, items, 6);
            if (n && (c == SDLK_DOWN || c == SDLK_UP || c == SDLK_PAGEDOWN || c == SDLK_PAGEUP)) {
                size_t at = g->page_start + (size_t)g->candidate;
                size_t delta = (c == SDLK_DOWN || c == SDLK_UP) ? 1 : 6;
                if (c == SDLK_DOWN || c == SDLK_PAGEDOWN)
                    at = (at + delta) % g->total_matches;
                else
                    at = (at + g->total_matches - delta % g->total_matches) % g->total_matches;
                g->page_start = at - at % 6;
                g->candidate = (int)(at % 6);
            } else if (c == SDLK_TAB && n) {
                const char *item = items[g->candidate < (int)n ? g->candidate : 0];
                if (!parse_string_set(&g->input, item, strlen(item)))
                    g->name_completed = g->prompt == PROMPT_COMMAND;
                if (g->prompt == PROMPT_ARGUMENT)
                    parse_string_append(&g->input, " ", 1);
                g->hint = NULL;
                g->candidate = 0;
                g->page_start = 0;
            }
        }
        g->redraw = true;
        return;
    }
    if (!ctrl && !alt && !g->e->pending_keys.len && g->listing &&
        parse_editor_view(g->e)->buffer == g->listing && (c == SDLK_RETURN || c == SDLK_KP_ENTER)) {
        ParseView *v = parse_editor_view(g->e);
        size_t line = parse_buffer_line_at(v->buffer, v->cursor);
        uint64_t *id = line ? parse_vector_at(&g->listing_ids, line - 1) : NULL;
        if (id) {
            for (size_t i = 0; i < g->e->buffers.len; i++) {
                ParseBuffer *b = *(ParseBuffer **)parse_vector_at(&g->e->buffers, i);
                if (parse_buffer_id(b) == *id) {
                    report(g, parse_editor_switch(g->e, i), "");
                    return;
                }
            }
        }
        report(g, PARSE_OK, "Choose a live buffer row. F2 refreshes the list.");
        return;
    }
    if (!ctrl && !alt && !g->e->pending_keys.len && settings_key(g, c))
        return;
    if (!ctrl && !alt && !g->e->pending_keys.len &&
        parse_editor_view(g->e)->buffer == g->directory.buffer) {
        if (c == SDLK_F5 || c == SDLK_BACKSPACE) {
            run(g, c == SDLK_F5 ? "directory-refresh" : "directory-parent", NULL);
            return;
        }
        if (c == SDLK_RETURN || c == SDLK_KP_ENTER) {
            ParseView *v = parse_editor_view(g->e);
            const ParseDirectoryEntry *entry =
                parse_directory_entry(&g->directory, parse_buffer_line_at(v->buffer, v->cursor));
            if (entry) {
                ParseString path = {0};
                if (!parse_string_append(&path, entry->path.data, entry->path.len)) {
                    if (entry->type == SDL_PATHTYPE_DIRECTORY)
                        report(g, browse_directory(g, path.data), NULL);
                    else
                        report(g, parse_editor_new(g->e, path.data), NULL);
                }
                parse_string_destroy(&path);
            }
            return;
        }
    }
    if (ctrl && (c == SDLK_EQUALS || c == SDLK_PLUS || c == SDLK_KP_PLUS)) {
        c = SDLK_EQUALS;
        shift = false;
    } else if (ctrl && (c == SDLK_MINUS || c == SDLK_KP_MINUS)) {
        c = SDLK_MINUS;
        shift = false;
    } else if (ctrl && c == SDLK_KP_0)
        c = SDLK_0;
    else if (c == SDLK_KP_ENTER)
        c = SDLK_RETURN;
    bool moving = c == SDLK_LEFT || c == SDLK_RIGHT || c == SDLK_UP || c == SDLK_DOWN ||
                  c == SDLK_HOME || c == SDLK_END || c == SDLK_PAGEUP || c == SDLK_PAGEDOWN;
    bool special = moving || c == SDLK_DELETE || c == SDLK_BACKSPACE || c == SDLK_INSERT ||
                   c == SDLK_RETURN || c == SDLK_TAB || (c >= SDLK_F1 && c <= SDLK_F12);
    if (!ctrl && !alt && !special && !g->e->pending_keys.len)
        return;
    g->typed_at = 0;
    char seq[64], keyname[32];
    const char *raw = SDL_GetKeyName(c);
    if (c == SDLK_SPACE)
        raw = "Space";
    if (c == SDLK_PAGEUP)
        raw = "PageUp";
    if (c == SDLK_PAGEDOWN)
        raw = "PageDown";
    if (alt && shift) {
        if (c == SDLK_SEMICOLON)
            raw = ":";
        if (c == SDLK_COMMA)
            raw = "<";
        if (c == SDLK_PERIOD)
            raw = ">";
        if (c == SDLK_5)
            raw = "%";
    }
    snprintf(keyname, sizeof keyname, "%s", raw);
    if (strlen(keyname) == 1)
        keyname[0] = (char)tolower((unsigned char)keyname[0]);
    bool shifted = shift && !moving && !alt;
    snprintf(seq, sizeof seq, "%s%s%s%s", ctrl ? "C-" : "", alt ? "M-" : "", shifted ? "S-" : "",
             keyname);
    bool handled = false;
    const char *cmd = NULL;
    ParseStatus r = parse_editor_key(g->e, seq, &handled, &cmd);
    if (r) {
        report(g, r, NULL);
        return;
    }
    if (!handled)
        return;
    if (!ctrl && !alt && strlen(keyname) == 1)
        snprintf(g->suppress, sizeof g->suppress, "%c", keyname[0]);
    if (cmd) {
        ParseView *v = parse_editor_view(g->e);
        if (moving && !alt) {
            if (!ctrl && !shift && v->selecting && v->mark != v->cursor &&
                ((c == SDLK_LEFT && !strcmp(cmd, "backward-char")) ||
                 (c == SDLK_RIGHT && !strcmp(cmd, "forward-char")))) {
                v->cursor =
                    c == SDLK_LEFT ? SDL_min(v->cursor, v->mark) : SDL_max(v->cursor, v->mark);
                v->selecting = false;
                v->goal_set = false;
                g->follow = g->redraw = true;
                return;
            }
            if (shift && !v->selecting) {
                v->mark = v->cursor;
                v->selecting = true;
            } else if (!shift)
                v->selecting = false;
        }
        run(g, cmd, NULL);
    }
    g->redraw = true;
}
static void event(Gui *g, SDL_Event *ev) {
#ifdef PARSE_HAVE_IBUS
    SDL_Event *input = parse_ibus_take(g->im, ev);
    if (input) {
        event(g, input);
        SDL_free(input);
        return;
    }
#endif
    switch (ev->type) {
    case SDL_EVENT_DROP_FILE:
        if (ev->drop.data && *ev->drop.data && g->prompt == PROMPT_NONE)
            run(g, "find-file", ev->drop.data);
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
    case SDL_EVENT_QUIT:
        run(g, "quit", NULL);
        break;
    case SDL_EVENT_RENDER_DEVICE_LOST:
        /* Release atlas and cached textures before destroying their renderer.
           Keep the window, editor and unsaved buffers alive during fallback. */
#ifdef PARSE_HAVE_TTF
        text_detach(&g->text);
#endif
        if (g->renderer)
            SDL_DestroyRenderer(g->renderer);
        g->renderer = NULL;
        g->font_size = 0;
        g->redraw = true;
        break;
    case SDL_EVENT_RENDER_DEVICE_RESET:
    case SDL_EVENT_RENDER_TARGETS_RESET:
        g->font_size = 0;
        g->redraw = true;
        break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        g->follow = true;
        g->redraw = true;
        break;
    case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
    case SDL_EVENT_WINDOW_RESIZED:
    case SDL_EVENT_WINDOW_EXPOSED:
        g->redraw = true;
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        g->dragging = false;
        g->wheel_zoom = 0;
        g->typed_at = 0;
        parse_string_destroy(&g->preedit);
        g->redraw = true;
        break;
    case SDL_EVENT_TEXT_EDITING: {
        g->typed_at = 0;
        const char *text = ev->edit.text ? ev->edit.text : "";
        if (*text)
            ++g->compositions;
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
        ++g->commits;
        parse_string_destroy(&g->preedit);
        if (g->suppress[0] && !strcmp(g->suppress, ev->text.text)) {
            g->suppress[0] = 0;
            break;
        }
        if (g->prompt == PROMPT_COMMAND && !strcmp(ev->text.text, " ")) {
            command_space(g, false);
        } else if (g->prompt != PROMPT_NONE) {
            edit_prompt(g, ev->text.text, strlen(ev->text.text));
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
        float amount = ev->wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -ev->wheel.y : ev->wheel.y;
        if (SDL_GetModState() & SDL_KMOD_CTRL) {
            g->wheel_lines = 0;
            g->wheel_zoom += amount;
            int steps = (int)SDL_clamp(g->wheel_zoom, -40.0f, 40.0f);
            g->wheel_zoom -= (float)steps;
            for (int j = 0; j < abs(steps); j++)
                run(g, steps > 0 ? "zoom-in" : "zoom-out", NULL);
            break;
        }
        g->wheel_zoom = 0;
        g->wheel_lines = SDL_clamp(g->wheel_lines + amount * 3.0f, -1000.0f, 1000.0f);
        int n = (int)g->wheel_lines;
        if (!n)
            break;
        g->wheel_lines -= (float)n;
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
    case SDL_EVENT_MOUSE_BUTTON_UP:
        if (ev->button.button == SDL_BUTTON_LEFT)
            g->dragging = false;
        break;
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
        bool motion = ev->type == SDL_EVENT_MOUSE_MOTION;
        if (g->prompt != PROMPT_NONE ||
            (motion ? (!g->dragging || !(ev->motion.state & SDL_BUTTON_LMASK))
                    : ev->button.button != SDL_BUTTON_LEFT))
            break;
        g->typed_at = 0;
        float x, y;
        if (!g->renderer ||
            !SDL_RenderCoordinatesFromWindow(g->renderer, motion ? ev->motion.x : ev->button.x,
                                             motion ? ev->motion.y : ev->button.y, &x, &y))
            break;
        for (int i = 0; i < g->e->view_count; i++) {
            SDL_FRect r = g->rects[i];
            if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h - g->row_h) {
                if (motion && g->e->active != i)
                    break;
                g->e->active = i;
                ParseView *v = parse_editor_view(g->e);
                v->goal_set = false;
                size_t line = min_size(v->top_line + (size_t)((y - r.y) / g->row_h),
                                       parse_buffer_line_count(v->buffer) - 1),
                       p = parse_buffer_line_start(v->buffer, line),
                       end = parse_buffer_line_end(v->buffer, line);
                float gutter = g->e->numbers == PARSE_NUMBERS_OFF ? 8 : 7 * g->char_w;
                ParseString visible = {0};
                float origin = r.x + gutter;
                if (visible_line(g, v, r, line, &p, end, &visible, &origin)) {
                    size_t pos = hit_test(g, v, p, &visible, x - origin);
                    if (motion || (SDL_GetModState() & SDL_KMOD_SHIFT)) {
                        if (!motion && !v->selecting)
                            v->mark = v->cursor;
                        v->cursor = pos;
                        v->selecting = v->mark != pos;
                    } else {
                        v->mark = v->cursor = pos;
                        v->selecting = false;
                        if (ev->button.clicks == 2)
                            run(g, "select-word", NULL);
                        if (ev->button.clicks >= 3)
                            run(g, "select-line", NULL);
                    }
                    g->dragging = true;
                }
#ifdef PARSE_HAVE_TTF
                text_finish_window(&g->text);
#endif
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
/* Use an isolated editor so startup extensions cannot override the test keys. */
static void test_press(Gui *g, SDL_Keycode code, SDL_Keymod mods) {
    SDL_Event ev = {.key = {.type = SDL_EVENT_KEY_DOWN, .key = code, .mod = mods}};
    event(g, &ev);
}
static void test_type(Gui *g, const char *s) {
    SDL_Event ev = {.text = {.type = SDL_EVENT_TEXT_INPUT, .text = s}};
    event(g, &ev);
}
static void test_submit(Gui *g, const char *s) {
    test_type(g, s);
    test_press(g, SDLK_RETURN, 0);
}
static bool check_shortcuts(void) {
    ParseEditor e;
    if (parse_editor_init(&e))
        return false;
    Gui gui = {.e = &e, .row_h = 16, .char_w = 8, .scale = 1}, *g = &gui;
    ParseView *v = parse_editor_view(&e);
    SDL_Keymod mods = SDL_GetModState();
    bool ok = false;
#define EXPECT(x)                                                                                  \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "Shortcut check failed at %d: %s\n", __LINE__, #x);                    \
            goto finish;                                                                           \
        }                                                                                          \
    } while (0)
    test_press(g, SDLK_EQUALS, SDL_KMOD_CTRL | SDL_KMOD_SHIFT);
    EXPECT(e.font_size == 17);
    test_press(g, SDLK_KP_MINUS, SDL_KMOD_CTRL);
    EXPECT(e.font_size == 16);
    test_press(g, SDLK_KP_PLUS, SDL_KMOD_CTRL);
    EXPECT(e.font_size == 17);
    test_press(g, SDLK_0, SDL_KMOD_CTRL);
    EXPECT(e.font_size == 16);
    SDL_SetModState(SDL_KMOD_CTRL);
    SDL_Event wheel = {.wheel = {.type = SDL_EVENT_MOUSE_WHEEL, .y = 0.5f}};
    event(g, &wheel);
    event(g, &wheel);
    EXPECT(e.font_size == 17);
    wheel.wheel.y = -1;
    event(g, &wheel);
    EXPECT(e.font_size == 16);
    SDL_SetModState(0);
    test_press(g, SDLK_X, SDL_KMOD_CTRL);
    test_press(g, SDLK_LCTRL, SDL_KMOD_CTRL);
    test_press(g, SDLK_S, SDL_KMOD_CTRL);
    EXPECT(g->prompt == PROMPT_SAVE);
    test_press(g, SDLK_ESCAPE, 0);
    test_press(g, SDLK_X, SDL_KMOD_ALT);
    test_submit(g, "choose-theme");
    EXPECT(g->prompt == PROMPT_THEME);
    test_type(g, "gruv");
    test_press(g, SDLK_DOWN, 0);
    test_press(g, SDLK_TAB, 0);
    EXPECT(!strcmp(g->input.data, "gruvbox-light") && !e.theme);
    test_press(g, SDLK_ESCAPE, 0);
    EXPECT(!e.theme);
    run(g, "choose-theme", NULL);
    test_submit(g, "unknownpalette");
    EXPECT(!e.theme && g->prompt == PROMPT_THEME);
    test_press(g, SDLK_U, SDL_KMOD_CTRL);
    test_submit(g, "gruber");
    EXPECT(e.theme == parse_theme_find("gruber-darker"));
    run(g, "choose-theme", NULL);
    test_press(g, SDLK_UP, 0);
    test_press(g, SDLK_RETURN, 0);
    EXPECT(e.theme == parse_theme_find("monokai"));
    run(g, "theme", "dark");
    EXPECT(!e.theme);
    test_press(g, SDLK_X, SDL_KMOD_ALT);
    if (!strcmp(SDL_GetCurrentVideoDriver(), "dummy")) {
        test_type(g, "goto-line");
        test_press(g, SDLK_A, SDL_KMOD_CTRL);
        test_press(g, SDLK_C, SDL_KMOD_CTRL);
        test_press(g, SDLK_X, SDL_KMOD_CTRL);
        EXPECT(!g->input.len);
        test_press(g, SDLK_V, SDL_KMOD_CTRL);
        EXPECT(g->input.len == 9 && !strcmp(g->input.data, "goto-line"));
        test_press(g, SDLK_U, SDL_KMOD_CTRL);
    }
    test_press(g, SDLK_PAGEDOWN, 0);
    EXPECT(g->prompt == PROMPT_COMMAND && g->page_start == 6);
    test_submit(g, "goto-line ");
    EXPECT(g->prompt == PROMPT_ARGUMENT);
    test_submit(g, "1");
    EXPECT(g->prompt == PROMPT_NONE);
    /* Exercise the same resolver used when arguments follow a command. */
    for (size_t i = 0; i < e.commands.len; i++) {
        const ParseCommand *c = parse_vector_at(&e.commands, i);
        EXPECT(resolve_name(g, c->name) && !strcmp(resolve_name(g, c->name), c->name));
    }
    for (size_t i = 0; i < SDL_arraysize(extra); i++)
        EXPECT(resolve_name(g, extra[i].name) &&
               !strcmp(resolve_name(g, extra[i].name), extra[i].name));
    for (size_t i = 0; i < SDL_arraysize(aliases); i++) {
        const char *alias = resolve_name(g, aliases[i].name);
        EXPECT(alias && !strcmp(canonical(g, alias), aliases[i].target));
        EXPECT(resolve_name(g, aliases[i].target));
    }
#define MX(s)                                                                                      \
    do {                                                                                           \
        test_press(g, SDLK_X, SDL_KMOD_ALT);                                                       \
        test_submit(g, s);                                                                         \
    } while (0)
    MX("");
    EXPECT(g->prompt == PROMPT_NONE);
    MX("  SET-VARIABLE    font-size  19");
    EXPECT(e.font_size == 19);
    MX("set-variable");
    test_type(g, "font-s");
    test_press(g, SDLK_TAB, 0);
    EXPECT(!strcmp(g->input.data, "font-size "));
    test_submit(g, "16");
    EXPECT(e.font_size == 16);
    MX("describe-variable");
    test_submit(g, "font-si");
    EXPECT(strstr(e.message.data, "font-size: 16"));
    MX("describe-function");
    test_type(g, "go-to-li");
    test_press(g, SDLK_TAB, 0);
    EXPECT(!strcmp(g->input.data, "go-to-line"));
    test_press(g, SDLK_RETURN, 0);
    EXPECT(strstr(e.message.data, "Jump to a line"));
    test_press(g, SDLK_X, SDL_KMOD_ALT);
    test_type(g, "find");
    test_press(g, SDLK_SPACE, 0);
    test_type(g, " ");
    EXPECT(!strcmp(g->input.data, "find-"));
    test_type(g, "file");
    test_press(g, SDLK_SPACE, 0);
    test_type(g, " ");
    test_type(g, "my");
    test_type(g, " ");
    test_type(g, "project");
    EXPECT(!strcmp(g->input.data, "find-file my project"));
    test_press(g, SDLK_U, SDL_KMOD_CTRL);
    test_type(g, "search");
    test_press(g, SDLK_SPACE, SDL_KMOD_SHIFT);
    test_type(g, " ");
    EXPECT(!strcmp(g->input.data, "search "));
    test_press(g, SDLK_U, SDL_KMOD_CTRL);
    test_type(g, "save");
    test_press(g, SDLK_TAB, 0);
    test_type(g, " ");
    EXPECT(!strcmp(g->input.data, "save "));
    test_press(g, SDLK_U, SDL_KMOD_CTRL);
    test_type(g, "set");
    test_type(g, " ");
    test_type(g, "variable");
    test_type(g, " ");
    test_submit(g, "font-size 16");
    EXPECT(g->prompt == PROMPT_NONE && e.font_size == 16);
    test_press(g, SDLK_O, SDL_KMOD_CTRL);
    test_type(g, "my");
    test_press(g, SDLK_SPACE, 0);
    test_type(g, " ");
    EXPECT(!strcmp(g->input.data, "my "));
    test_press(g, SDLK_ESCAPE, 0);
    test_press(g, SDLK_O, SDL_KMOD_CTRL);
    test_type(g, "projec/م.txt");
    test_press(g, SDLK_HOME, 0);
    test_press(g, SDLK_RIGHT, SDL_KMOD_CTRL);
    test_type(g, "t");
    EXPECT(!strcmp(g->input.data, "project/م.txt"));
    test_press(g, SDLK_DELETE, 0);
    EXPECT(!strcmp(g->input.data, "projectم.txt"));
    test_press(g, SDLK_A, SDL_KMOD_CTRL);
    test_type(g, "a👩‍💻b");
    test_press(g, SDLK_LEFT, 0);
    test_press(g, SDLK_BACKSPACE, 0);
    EXPECT(!strcmp(g->input.data, "ab"));
    test_press(g, SDLK_ESCAPE, 0);
    MX("not-a-parse-command 2");
    EXPECT(g->prompt == PROMPT_COMMAND && g->hint);
    test_press(g, SDLK_U, SDL_KMOD_CTRL);
    test_submit(g, "spl 1");
    EXPECT(g->prompt == PROMPT_COMMAND && g->hint && e.view_count == 1);
    test_press(g, SDLK_U, SDL_KMOD_CTRL);
    test_submit(g, "split-window-r");
    EXPECT(e.view_count == 2);
    MX("quit-window");
    EXPECT(e.view_count == 1);
    test_press(g, SDLK_X, SDL_KMOD_ALT);
    test_type(g, "find-file ..");
    test_press(g, SDLK_TAB, 0);
    EXPECT(g->prompt == PROMPT_OPEN && g->input.len > 2 && !g->hint);
    test_press(g, SDLK_U, SDL_KMOD_CTRL);
    test_submit(g, "__parse_missing_folder_7DE2__/missing/file");
    EXPECT(g->prompt == PROMPT_OPEN && g->input.len && g->hint);
    test_press(g, SDLK_BACKSPACE, SDL_KMOD_CTRL);
    EXPECT(!strstr(g->input.data, "missing/file"));
    test_press(g, SDLK_ESCAPE, 0);
    EXPECT(g->prompt == PROMPT_NONE && !g->paths.names.len && !g->hint);
    test_press(g, SDLK_O, SDL_KMOD_CTRL);
    EXPECT(g->prompt == PROMPT_OPEN);
    test_type(g, ".");
    test_press(g, SDLK_RETURN, SDL_KMOD_CTRL);
    EXPECT(g->prompt == PROMPT_CREATE && g->hint && g->input.len);
    test_press(g, SDLK_ESCAPE, 0);
    ParseBuffer *original = parse_editor_view(&e)->buffer;
    MX("new-buffer");
    EXPECT(parse_editor_view(&e)->buffer != original);
    test_press(g, SDLK_F2, 0);
    EXPECT(parse_editor_view(&e)->buffer == g->listing);
    test_press(g, SDLK_RETURN, 0);
    EXPECT(parse_editor_view(&e)->buffer == original);
    MX("switch-buffer 2");
    EXPECT(parse_editor_view(&e)->buffer != original);
    MX("switch-to-buffer 1");
    EXPECT(parse_editor_view(&e)->buffer == original);
#undef MX
    test_press(g, SDLK_X, SDL_KMOD_ALT);
    test_submit(g, "desktop-keymap");
    EXPECT(e.desktop);
    EXPECT(!parse_editor_insert(&e, "one two one", 11));
    test_press(g, SDLK_HOME, SDL_KMOD_CTRL);
    test_press(g, SDLK_RIGHT, SDL_KMOD_CTRL | SDL_KMOD_SHIFT);
    EXPECT(v->selecting && v->cursor == 3 && v->mark == 0);
    if (!strcmp(SDL_GetCurrentVideoDriver(), "dummy")) {
        test_press(g, SDLK_X, SDL_KMOD_CTRL);
        EXPECT(parse_buffer_size(v->buffer) == 8);
        test_press(g, SDLK_V, SDL_KMOD_CTRL);
        EXPECT(parse_buffer_size(v->buffer) == 11);
    }
    test_press(g, SDLK_H, SDL_KMOD_CTRL | SDL_KMOD_SHIFT);
    EXPECT(g->prompt == PROMPT_ARGUMENT);
    test_submit(g, "one");
    EXPECT(g->prompt == PROMPT_REPLACEMENT);
    test_submit(g, "1");
    EXPECT(parse_buffer_size(v->buffer) == 7);
    test_press(g, SDLK_Z, SDL_KMOD_CTRL);
    EXPECT(parse_buffer_size(v->buffer) == 11);
    test_press(g, SDLK_A, SDL_KMOD_CTRL);
    EXPECT(v->selecting && v->cursor == 11 && v->mark == 0);
    test_press(g, SDLK_F, SDL_KMOD_CTRL);
    EXPECT(g->prompt == PROMPT_SEARCH);
    test_submit(g, "one");
    EXPECT(v->cursor == 3);
    test_press(g, SDLK_F3, 0);
    EXPECT(v->cursor == 11);
    test_press(g, SDLK_F3, SDL_KMOD_SHIFT);
    EXPECT(v->cursor == 3);
    test_press(g, SDLK_F, SDL_KMOD_CTRL);
    test_press(g, SDLK_R, SDL_KMOD_ALT);
    test_press(g, SDLK_C, SDL_KMOD_ALT);
    test_submit(g, "O.e");
    EXPECT(e.search.ignore_case && e.search.regex && v->cursor == 11);
    test_press(g, SDLK_H, SDL_KMOD_CTRL | SDL_KMOD_SHIFT);
    test_press(g, SDLK_UP, 0);
    EXPECT(g->input.data && !strcmp(g->input.data, "O.e"));
    test_press(g, SDLK_UP, 0);
    EXPECT(!strcmp(g->input.data, "one"));
    test_press(g, SDLK_DOWN, 0);
    test_press(g, SDLK_RETURN, 0);
    EXPECT(g->prompt == PROMPT_REPLACEMENT);
    test_submit(g, "[$0]");
    EXPECT(parse_buffer_size(v->buffer) == 15);
    test_press(g, SDLK_Z, SDL_KMOD_CTRL);
    EXPECT(parse_buffer_size(v->buffer) == 11);
    test_press(g, SDLK_X, SDL_KMOD_ALT);
    test_submit(g, "search-regex");
    EXPECT(g->prompt == PROMPT_SEARCH);
    test_submit(g, "[");
    EXPECT(strstr(e.message.data, "Pattern"));
    test_press(g, SDLK_R, SDL_KMOD_ALT);
    test_press(g, SDLK_C, SDL_KMOD_ALT);
    EXPECT(!e.search.regex && !e.search.ignore_case);
    test_press(g, SDLK_F1, 0);
    EXPECT(g->help && parse_buffer_find(g->help, 0, "zoom-in", 7) != SIZE_MAX);
    test_press(g, SDLK_ESCAPE, 0);
    EXPECT(parse_buffer_size(v->buffer) == 11);
    test_press(g, SDLK_F12, 0);
    EXPECT(!e.desktop);
    test_press(g, SDLK_X, SDL_KMOD_ALT);
    test_submit(g, "list-commands");
    EXPECT(parse_buffer_find(g->help, 0, "replace-all", 11) != SIZE_MAX);
    for (size_t i = 0; i < e.bindings.len; i++) {
        ParseBinding *binding = parse_vector_at(&e.bindings, i);
        for (int profile = 0; profile < 2; profile++) {
            e.desktop = profile != 0;
            const char *name = parse_binding_command(&e, binding);
            if (!name)
                continue;
#ifndef PARSE_HAVE_SCHEME
            if (!strcmp(name, "eval-expression"))
                continue;
#endif
            EXPECT(parse_buffer_find(g->help, 0, name, strlen(name)) != SIZE_MAX);
        }
    }
    EXPECT(!parse_editor_switch(&e, 0));
    ParseBuffer *origin = v->buffer;
    run(g, "customize", NULL);
    EXPECT(g->settings && v->buffer == g->settings);
    test_press(g, SDLK_RIGHT, 0);
    test_press(g, SDLK_ESCAPE, 0);
    EXPECT(v->buffer == origin);
    SDL_Event drop = {.drop = {.type = SDL_EVENT_DROP_FILE, .data = "."}};
    event(g, &drop);
    EXPECT(g->directory.buffer && v->buffer == g->directory.buffer);
    run(g, "directory-refresh", NULL);
    test_press(g, SDLK_ESCAPE, 0);
    EXPECT(v->buffer == origin);
    run(g, "new-buffer", NULL);
    EXPECT(!parse_editor_insert(&e, "[例(a)]\n1\n2", 12));
    v->cursor = 0;
    test_press(g, SDLK_RIGHTBRACKET, SDL_KMOD_CTRL);
    EXPECT(v->cursor == 7 && !v->selecting);
    test_press(g, SDLK_RIGHTBRACKET, SDL_KMOD_CTRL | SDL_KMOD_SHIFT);
    EXPECT(v->mark == 0 && v->cursor == 8 && v->selecting);
    wheel.wheel.y = -0.125f;
    for (int k = 0; k < 3; ++k)
        event(g, &wheel);
    EXPECT(v->top_line == 1);
#ifdef PARSE_HAVE_SYNTAX
    run(g, "new-buffer", NULL);
    EXPECT(!parse_buffer_set_mode(v->buffer, "python"));
    const char *sample = "def first(): pass\ndef second(): pass";
    EXPECT(!parse_editor_insert(&e, sample, strlen(sample)));
    test_press(g, SDLK_F7, 0);
    EXPECT(v->cursor == 0);
    test_press(g, SDLK_F7, 0);
    EXPECT(v->cursor == 18);
    test_press(g, SDLK_M, SDL_KMOD_CTRL | SDL_KMOD_SHIFT);
    EXPECT(v->selecting && v->mark == 18 && v->cursor == strlen(sample));
    test_press(g, SDLK_F7, SDL_KMOD_SHIFT);
    EXPECT(!v->selecting && v->cursor == 18);
    EXPECT(!parse_editor_replace(&e, 0, strlen(sample), "def x(: pass", 12));
    test_press(g, SDLK_F4, 0);
    EXPECT(e.message.data &&
           (strstr(e.message.data, "ERROR") || strstr(e.message.data, "Missing")));
#endif
    ok = true;
finish:
    parse_directory_destroy(&g->directory);
    SDL_SetModState(mods);
    reset_choices(g);
    parse_vector_destroy(&g->listing_ids);
    parse_string_destroy(&g->draft);
    parse_string_destroy(&g->input);
    parse_string_destroy(&g->replacement);
    parse_editor_destroy(&e);
#undef EXPECT
    return ok;
}
static void test_click(Gui *g, SDL_Event click) {
    SDL_RenderCoordinatesToWindow(g->renderer, click.button.x, click.button.y, &click.button.x,
                                  &click.button.y);
    event(g, &click);
}
int parse_gui_run(ParseEditor *e, bool software, bool smoke) {
    SDL_SetHint(SDL_HINT_IME_IMPLEMENTED_UI, "composition");
    SDL_SetAppMetadata("Parse", PARSE_VERSION, "io.github.InsAnKiNg99.Parse");
    if (!SDL_Init(SDL_INIT_VIDEO)) {
        fprintf(stderr, "SDL: %s\n", SDL_GetError());
        return 1;
    }
    Gui g = {.e = e, .scale = 1, .row_h = 14, .char_w = 8, .follow = true, .redraw = true};
    g.window = SDL_CreateWindow("Parse", 1100, 720,
                                SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                    (smoke ? SDL_WINDOW_HIDDEN : 0));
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
#ifdef PARSE_HAVE_IBUS
    const char *direct = SDL_getenv("PARSE_IBUS");
    if (!smoke && direct && !strcmp(direct, "1")) {
        g.im = parse_ibus_open(g.window);
        if (!g.im)
            fprintf(stderr, "Direct IBus unavailable, using SDL input\n");
    }
#endif
    if (!smoke && !e->message.len)
        parse_editor_message(
            e, e->desktop ? "Desktop keys    F1 shortcuts    Alt+X commands    F12 Classic keys"
                          : "Classic keys    F1 shortcuts    Alt+X commands    F12 desktop keys");
    g.verify_frame = smoke;
    draw(&g);
    int exit_code = 0;
    if (smoke) {
        if (!check_shortcuts())
            exit_code = 1;
        else
            puts("Shortcut and M-x checks passed");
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
        /* Exercise preview painting through the current backend, including the
           page boundary and wraparound, without committing a temporary choice. */
        size_t starting_theme = e->theme;
        run(&g, "choose-theme", NULL);
        for (size_t i = 0; i < parse_theme_count; ++i) {
            draw(&g);
            if (g.paint_theme != (starting_theme + i) % parse_theme_count ||
                e->theme != starting_theme) {
                fprintf(stderr, "Palette preview mismatch at %zu\n", i);
                exit_code = 1;
                break;
            }
            test_press(&g, SDLK_DOWN, 0);
        }
        test_press(&g, SDLK_ESCAPE, 0);
        if (g.prompt != PROMPT_NONE || e->theme != starting_theme)
            exit_code = 1;
        else if (!exit_code)
            printf("Verified %zu live theme previews and cancellation\n", parse_theme_count);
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
            SDL_Event urdu_event = {.text = {.type = SDL_EVENT_TEXT_INPUT, .text = "پاکستان"}};
            event(&g, &urdu_event);
            if (parse_buffer_size(doc) != strlen(urdu_event.text.text) ||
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
                           .button = SDL_BUTTON_LEFT,
                           .x = g.rects[e->active].x + margin + width(&g, combined, 3) * 0.85f,
                           .y = g.rects[e->active].y + 2}};
            test_click(&g, click);
            if (current->cursor != 3 || parse_editor_command(e, "undo", NULL))
                exit_code = 1;
#ifdef PARSE_HAVE_TTF
            if (g.text.primary) {
                const char urdu[] = "پاکستان";
                if (parse_editor_insert(e, urdu, sizeof urdu - 1))
                    exit_code = 1;
                draw(&g);
                click.button.x = g.rects[e->active].x + g.rects[e->active].w - 3;
                test_click(&g, click);
                if (current->cursor != 0)
                    exit_code = 1;
                click.button.x = g.rects[e->active].x + margin;
                test_click(&g, click);
                if (current->cursor != sizeof urdu - 1 || parse_editor_command(e, "undo", NULL))
                    exit_code = 1;
                const char mixed[] = "abc שלום xyz";
                if (parse_editor_insert(e, mixed, sizeof mixed - 1))
                    exit_code = 1;
                current->mark = 2;
                current->cursor = 8;
                current->selecting = true;
                draw(&g);
                const BidiLine *resolved = text_layout(&g.text, mixed, sizeof mixed - 1);
                if (!resolved || resolved->count != 3 || !resolved->runs[1].rtl)
                    exit_code = 1;
                else {
                    const BidiRun *hebrew = &resolved->runs[1];
                    click.button.x =
                        g.rects[e->active].x + margin + hebrew->x + hebrew->width - 0.25f;
                    test_click(&g, click);
                    if (current->cursor != 4)
                        exit_code = 1;
                }
                if (parse_editor_command(e, "undo", NULL))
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
            if (g.prompt != PROMPT_ARGUMENT)
                exit_code = 1;
            SDL_KeyboardEvent esc = {.key = SDLK_ESCAPE};
            key(&g, &esc);
            if (e->numbers != PARSE_NUMBERS_OFF)
                exit_code = 1;
            run(&g, "package-activate", "yes");
            if (e->numbers != PARSE_NUMBERS_RELATIVE || g.preview_id)
                exit_code = 1;
        }
#endif
        ParseLineNumbers initial = e->numbers;
        size_t theme = e->theme;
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
            e->font_size == size || e->theme == theme) {
            fprintf(stderr, "Settings interaction failed\n");
            exit_code = 1;
        }
        ParseBuffer *preserved = parse_editor_view(e)->buffer;
        SDL_Event lost = {.type = SDL_EVENT_RENDER_DEVICE_LOST};
        event(&g, &lost);
        g.captured = false;
        g.frame_ok = false;
        draw(&g);
        if (!g.renderer || !g.frame_ok || parse_editor_view(e)->buffer != preserved)
            exit_code = 1;
        else
            printf("Simulated device loss recovered with %s\n", SDL_GetRendererName(g.renderer));
    } else
        while (!e->quit_requested) {
            SDL_Event ev;
#ifdef PARSE_HAVE_IBUS
            parse_ibus_pump(g.im);
#endif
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
    if (SDL_getenv("PARSE_INPUT_CHECK"))
        printf("Parse input check driver=%s renderer=%s preedits=%u commits=%u\n",
               SDL_GetCurrentVideoDriver(),
               g.renderer ? SDL_GetRendererName(g.renderer) : "unavailable", g.compositions,
               g.commits);
    parse_native_destroy(&g.native);
    parse_job_destroy(&g.job);
    reset_choices(&g);
    parse_vector_destroy(&g.listing_ids);
    parse_directory_destroy(&g.directory);
#ifdef PARSE_HAVE_IBUS
    parse_ibus_close(g.im);
#endif
    SDL_StopTextInput(g.window);
    parse_string_destroy(&g.input);
    parse_string_destroy(&g.preedit);
    parse_string_destroy(&g.draft);
    parse_string_destroy(&g.replacement);
#ifdef PARSE_HAVE_TTF
    text_close(&g.text);
    TTF_Quit();
#endif
    if (g.renderer)
        SDL_DestroyRenderer(g.renderer);
    SDL_DestroyWindow(g.window);
    SDL_Quit();
    return exit_code;
}
