#include "text_render.h"
#include "utf8proc.h"
#include <stdlib.h>
#include <string.h>

static void add_font(TextRenderer *t, const char *path, float size) {
    if (!path || !*path || t->count == TEXT_FONTS)
        return;
    TTF_Font *font = TTF_OpenFont(path, size);
    if (!font)
        return;
    if (!TTF_FontIsScalable(font)) {
        /* Fixed bitmap strikes need explicit scaling to the editor row. */
        if (!t->emoji_font)
            t->emoji_font = font;
        else
            TTF_CloseFont(font);
    } else if (!t->primary)
        t->primary = font;
    else if (TTF_AddFallbackFont(t->primary, font))
        t->fallbacks[t->count++] = font;
    else
        TTF_CloseFont(font);
}

void text_open(TextRenderer *t, float size) {
    add_font(t, getenv("PARSE_FONT"), size);
#ifdef _WIN32
    if (!t->primary)
        add_font(t, "C:/Windows/Fonts/consola.ttf", size);
#else
    if (!t->primary)
        add_font(t, "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf", size);
    if (!t->primary)
        add_font(t, "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf", size);
#endif
    add_font(t, getenv("PARSE_FALLBACK_FONT"), size);
#ifdef _WIN32
    add_font(t, "C:/Windows/Fonts/segoeui.ttf", size);
    add_font(t, "C:/Windows/Fonts/tahoma.ttf", size);
    add_font(t, "C:/Windows/Fonts/msyh.ttc", size);
#else
    add_font(t, "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", size);
    add_font(t, "/usr/share/fonts/truetype/noto/NotoNaskhArabic-Regular.ttf", size);
    add_font(t, "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", size);
    add_font(t, "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf", size);
    add_font(t, "/usr/share/fonts/truetype/noto/NotoSansBengali-Regular.ttf", size);
#endif
}

static void discard_bitmap(TextRenderer *t, TextRun *run) {
    if (run->bitmap) {
        SDL_DestroyTexture(run->bitmap);
        t->bitmap_bytes -= run->bitmap_bytes;
        run->bitmap = NULL;
        run->bitmap_bytes = 0;
    }
}

static void discard(TextRenderer *t, TextRun *run) {
    if (run->text) {
        discard_bitmap(t, run);
        t->bytes -= run->len;
        TTF_DestroyText(run->text);
        *run = (TextRun){0};
    }
}

static void clear_layouts(TextRenderer *t) {
    for (size_t i = 0; i < SDL_arraysize(t->recent); ++i)
        bidi_clear(&t->recent[i]);
    t->next_line = t->layout_bytes = 0;
    bidi_clear(&t->line);
    bidi_clear(&t->clipped);
    free(t->context);
    t->context = NULL;
    t->context_len = 0;
    t->windowed = false;
}
void text_set_tab_width(TextRenderer *t, int width) {
    if (width >= 1 && width <= 8 && t->tab_width != width) {
        clear_layouts(t);
        t->tab_width = width;
    }
}
static void clear_engine(TextRenderer *t) {
    clear_layouts(t);
    for (size_t i = 0; i < TEXT_SLOTS; i++)
        discard(t, &t->slots[i]);
    if (t->engine)
        TTF_DestroyRendererTextEngine(t->engine);
    t->engine = NULL;
    for (size_t i = 0; i < EMOJI_SLOTS; i++) {
        if (t->emoji[i].texture)
            SDL_DestroyTexture(t->emoji[i].texture);
        t->emoji[i] = (Emoji){0};
    }
}

void text_detach(TextRenderer *t) {
    clear_engine(t);
    t->renderer = NULL;
}
void text_close(TextRenderer *t) {
    clear_engine(t);
    if (t->primary)
        TTF_CloseFont(t->primary);
    if (t->emoji_font)
        TTF_CloseFont(t->emoji_font);
    for (size_t i = 0; i < t->count; i++)
        TTF_CloseFont(t->fallbacks[i]);
    *t = (TextRenderer){0};
}

void text_reset(TextRenderer *t, SDL_Renderer *renderer, float size) {
    clear_engine(t);
    t->renderer = renderer;
    t->size = size;
    const char *driver = SDL_GetRendererName(renderer);
    t->software = driver && !strcmp(driver, "software");
    if (!t->primary)
        return;
    if (t->emoji_font && TTF_FontIsScalable(t->emoji_font))
        TTF_SetFontSize(t->emoji_font, size);
    for (size_t i = 0; i < t->count; i++)
        TTF_SetFontSize(t->fallbacks[i], size);
    TTF_SetFontSize(t->primary, size);
    if (!t->tab_width)
        t->tab_width = 4;
    int height;
    if (!TTF_GetStringSize(t->primary, " ", 1, &t->space_width, &height) || t->space_width < 1)
        t->space_width = 1;
    SDL_PropertiesID props = SDL_CreateProperties();
    if (!props)
        return;
    if (SDL_SetPointerProperty(props, TTF_PROP_RENDERER_TEXT_ENGINE_RENDERER, renderer) &&
        SDL_SetNumberProperty(props, TTF_PROP_RENDERER_TEXT_ENGINE_ATLAS_TEXTURE_SIZE, 512))
        t->engine = TTF_CreateRendererTextEngineWithProperties(props);
    SDL_DestroyProperties(props);
}

static bool covers(TTF_Font *font, const char *str, size_t len) {
    for (size_t i = 0; i < len;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t n =
            utf8proc_iterate((const utf8proc_uint8_t *)str + i, (utf8proc_ssize_t)(len - i), &cp);
        if (n <= 0)
            return false;
        /* Joiners and variation selectors participate in shaping without
           requiring standalone glyphs in the candidate font. */
        if (cp != 0x200c && cp != 0x200d && !(cp >= 0xfe00 && cp <= 0xfe0f) &&
            !TTF_FontHasGlyph(font, (Uint32)cp))
            return false;
        i += (size_t)n;
    }
    return true;
}

/* Open extra script fonts only on first use. Cache failed probes as well. */
static void script_font(TextRenderer *t, const char *script) {
    if (!script)
        return;
    static const struct {
        const char *tag, *file;
    } scripts[] = {
#ifdef _WIN32
        {"Deva", "Nirmala"},  {"Guru", "Nirmala"}, {"Beng", "Nirmala"}, {"Gujr", "Nirmala"},
        {"Orya", "Nirmala"},  {"Taml", "Nirmala"}, {"Telu", "Nirmala"}, {"Knda", "Nirmala"},
        {"Mlym", "Nirmala"},  {"Sinh", "Nirmala"}, {"Mymr", "mmrtext"}, {"Khmr", "LeelawUI"},
        {"Lao ", "LeelawUI"}, {"Thai", "LeelawUI"}
#else
        {"Guru", "Gurmukhi"},
        {"Gujr", "Gujarati"},
        {"Orya", "Oriya"},
        {"Taml", "Tamil"},
        {"Telu", "Telugu"},
        {"Knda", "Kannada"},
        {"Mlym", "Malayalam"},
        {"Sinh", "Sinhala"},
        {"Lao ", "Lao"},
        {"Thai", "Thai"},
        {"Mymr", "Myanmar"},
        {"Khmr", "Khmer"}
#endif
    };
    for (size_t i = 0; i < SDL_arraysize(scripts); i++) {
        if (strcmp(scripts[i].tag, script))
            continue;
        Uint32 bit = 1u << i;
        if (t->attempted_fonts & bit)
            return;
        for (size_t j = i; j < SDL_arraysize(scripts); j++)
            if (!strcmp(scripts[i].file, scripts[j].file))
                t->attempted_fonts |= 1u << j;
        char path[160];
#ifdef _WIN32
        SDL_snprintf(path, sizeof path, "C:/Windows/Fonts/%s.ttf", scripts[i].file);
#else
        SDL_snprintf(path, sizeof path, "/usr/share/fonts/truetype/noto/NotoSans%s-Regular.ttf",
                     scripts[i].file);
#endif
        add_font(t, path, t->size);
        return;
    }
}
static TextRun *get_run(TextRenderer *t, const char *str, size_t len, bool rtl,
                        const char *script) {
    Uint32 tag = script && strcmp(script, "Latn") ? TTF_StringToTag(script) : 0;
    if (!t->engine || !len || len > TEXT_BYTES)
        return NULL;
    TextRun *slot = &t->slots[0];
    for (size_t i = 0; i < TEXT_SLOTS; i++) {
        TextRun *run = &t->slots[i];
        if (run->len == len && run->rtl == rtl && run->script == tag &&
            !memcmp(run->text->text, str, len)) {
            run->age = ++t->clock;
            t->hits++;
            return run;
        }
        if (run->age < slot->age)
            slot = run;
    }
    discard(t, slot);
    while (t->bytes + len > TEXT_BYTES) {
        TextRun *oldest = NULL;
        for (size_t i = 0; i < TEXT_SLOTS; i++)
            if (t->slots[i].text && (!oldest || t->slots[i].age < oldest->age))
                oldest = &t->slots[i];
        if (!oldest)
            return NULL;
        discard(t, oldest);
    }
    TTF_Font *font = t->primary;
    /* Keep joining letters in one shaping run when a fallback covers the line. */
    if ((tag || rtl) && !covers(font, str, len)) {
        script_font(t, script);
        for (size_t i = 0; i < t->count; i++)
            if (covers(t->fallbacks[i], str, len)) {
                font = t->fallbacks[i];
                break;
            }
    }
    TTF_Text *text = TTF_CreateText(t->engine, font, str, len);
    if (!text)
        return NULL;
    if (tag)
        TTF_SetTextScript(text, tag);
    if (rtl && !TTF_SetTextDirection(text, TTF_DIRECTION_RTL)) {
        TTF_DestroyText(text);
        return NULL;
    }
    int w = 0, h = 0;
    if (!TTF_GetTextSize(text, &w, &h)) {
        TTF_DestroyText(text);
        return NULL;
    }
    *slot = (TextRun){
        .text = text, .len = len, .age = ++t->clock, .width = w, .rtl = rtl, .script = tag};
    t->bytes += len;
    return slot;
}

/* A shaping cluster can contain multiple graphemes of unequal byte length.
   Allocate caret stops by grapheme count, never by UTF-8 byte length. */
static float cluster_fraction(const char *s, size_t n, size_t offset) {
    if (!offset)
        return 0;
    if (offset >= n)
        return 1;
    utf8proc_int32_t prev = 0, state = 0;
    size_t count = 0, before = 0;
    for (size_t i = 0; i < n;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t k =
            utf8proc_iterate((const utf8proc_uint8_t *)s + i, (utf8proc_ssize_t)(n - i), &cp);
        if (k <= 0)
            return 0;
        if (!i || utf8proc_grapheme_break_stateful(prev, cp, &state)) {
            if (i <= offset)
                before = count;
            count++;
        }
        prev = cp;
        i += (size_t)k;
    }
    return count ? (float)before / (float)count : 0;
}
static float run_position(TextRenderer *t, TextRun *run, const char *str, size_t len,
                          size_t offset) {
    if (!len)
        return 0;
    if (run) {
        if (!offset)
            return run->rtl ? (float)run->width : 0;
        if (offset >= len)
            return run->rtl ? 0 : (float)run->width;
        TTF_SubString sub;
        if (TTF_GetTextSubString(run->text, (int)offset, &sub) && sub.length > 0 &&
            sub.rect.w > 0 && sub.offset >= 0 && (size_t)sub.offset <= offset &&
            (size_t)sub.length <= len - (size_t)sub.offset &&
            offset < (size_t)sub.offset + (size_t)sub.length &&
            (run->rtl || run->script || offset > (size_t)sub.offset || sub.length > 1)) {
            float part =
                cluster_fraction(str + sub.offset, (size_t)sub.length, offset - (size_t)sub.offset);
            float start = (float)sub.rect.x, end = start + (float)sub.rect.w;
            if (sub.offset == 0) {
                if (run->rtl)
                    end = (float)run->width;
                else
                    start = 0;
            }
            if ((size_t)sub.offset + (size_t)sub.length == len) {
                if (run->rtl)
                    start = 0;
                else
                    end = (float)run->width;
            }
            return start + (run->rtl ? 1 - part : part) * (end - start);
        }
    }
    if (!offset)
        return 0;
    int w = 0, h = 0;
    TTF_GetStringSize(t->primary, str, offset, &w, &h);
    return run && run->rtl ? (float)(run->width - w) : (float)w;
}

/* Font strikes such as Noto Color Emoji may be much taller than a text row.
   Render each supported pictographic cluster once and scale it as a unit. */
static SDL_Texture *emoji_texture(TextRenderer *t, const char *s, size_t len, Uint32 first) {
    if (!t->checked_emoji && !t->emoji_font) {
        t->checked_emoji = true;
#ifdef _WIN32
        const char *path = "C:/Windows/Fonts/seguiemj.ttf";
#else
        const char *path = "/usr/share/fonts/truetype/noto/NotoColorEmoji.ttf";
#endif
        t->emoji_font = TTF_OpenFont(path, (float)TTF_GetFontHeight(t->primary));
    }
    if (!t->emoji_font || len >= EMOJI_KEY)
        return NULL;
    for (size_t i = 0; i < EMOJI_SLOTS; i++) {
        Emoji *item = &t->emoji[i];
        if (item->texture && strlen(item->key) == len && !memcmp(s, item->key, len))
            return item->texture;
    }
    if (!TTF_FontHasGlyph(t->emoji_font, first))
        return NULL;
    SDL_Color white = {255, 255, 255, 255};
    SDL_Surface *surface = TTF_RenderText_Blended(t->emoji_font, s, len, white);
    if (!surface)
        return NULL;
    SDL_Texture *texture = SDL_CreateTextureFromSurface(t->renderer, surface);
    SDL_DestroySurface(surface);
    if (!texture)
        return NULL;
    Emoji *slot = &t->emoji[t->next_emoji++ % EMOJI_SLOTS];
    if (slot->texture)
        SDL_DestroyTexture(slot->texture);
    memcpy(slot->key, s, len);
    slot->key[len] = 0;
    slot->texture = texture;
    return texture;
}

/* CPU rendering is faster with one blit per line than one quad per glyph.
   Keep a separate byte budget for reusable 32-bit line textures. */
static bool software_blit(TextRenderer *t, TextRun *run, SDL_Color color, float x, float y) {
    if (run->bitmap && SDL_memcmp(&color, &run->bitmap_color, sizeof color))
        discard_bitmap(t, run);
    if (!run->bitmap) {
        if (run->width <= 0 || run->width > 4096)
            return false;
        SDL_Surface *surface = TTF_RenderText_Blended(t->primary, run->text->text, run->len, color);
        if (!surface)
            return false;
        size_t bytes = (size_t)surface->w * (size_t)surface->h * 4;
        if (bytes > SOFTWARE_BYTES) {
            SDL_DestroySurface(surface);
            return false;
        }
        while (t->bitmap_bytes + bytes > SOFTWARE_BYTES) {
            TextRun *oldest = NULL;
            for (size_t i = 0; i < TEXT_SLOTS; i++)
                if (t->slots[i].bitmap && (!oldest || t->slots[i].bitmap_age < oldest->bitmap_age))
                    oldest = &t->slots[i];
            if (!oldest)
                break;
            discard_bitmap(t, oldest);
        }
        run->bitmap = SDL_CreateTextureFromSurface(t->renderer, surface);
        SDL_DestroySurface(surface);
        if (!run->bitmap)
            return false;
        run->bitmap_color = color;
        run->bitmap_bytes = bytes;
        t->bitmap_bytes += bytes;
    }
    run->bitmap_age = run->age;
    SDL_FRect rect = {x, y, (float)run->bitmap->w, (float)run->bitmap->h};
    return SDL_RenderTexture(t->renderer, run->bitmap, NULL, &rect);
}

static bool draw_run(TextRenderer *t, TextRun *run, SDL_Color color, float x, float y) {
    if (!run)
        return false;
    if (!(t->software && !run->rtl && !run->script && software_blit(t, run, color, x, y))) {
        if (!TTF_SetTextColor(run->text, color.r, color.g, color.b, color.a) ||
            !TTF_DrawRendererText(run->text, x, y))
            return false;
    }
    t->draws++;
    return true;
}

static TextRun *piece_run(TextRenderer *t, const char *s, const BidiRun *p) {
    return get_run(t, s + p->start, p->end - p->start, p->rtl, p->script);
}
/* Keep the active line separate. Scrolling back or repainting a visible page
   reuses measured geometry even when its original glyph runs have been evicted. */
enum { LAYOUT_BUDGET = 256 * 1024 };
static size_t layout_size(const BidiLine *line) {
    return line->len + line->count * sizeof(BidiRun);
}
static void remember_line(TextRenderer *t) {
    size_t bytes = layout_size(&t->line);
    if (!bytes || bytes > LAYOUT_BUDGET) {
        bidi_clear(&t->line);
        return;
    }
    do {
        BidiLine *slot = &t->recent[t->next_line];
        t->layout_bytes -= layout_size(slot);
        bidi_clear(slot);
        t->next_line = (t->next_line + 1) % SDL_arraysize(t->recent);
        if (t->layout_bytes + bytes <= LAYOUT_BUDGET) {
            *slot = t->line;
            t->line = (BidiLine){0};
            t->layout_bytes += bytes;
            return;
        }
    } while (true);
}
static const BidiLine *layout_window(TextRenderer *t, const char *s, size_t len, const char *full,
                                     size_t total, size_t start, bool clipped, BidiBase direction) {
    if (!t->engine || !len || len > TEXT_BYTES)
        return NULL;
    if (!clipped && t->line.len == len && !memcmp(t->line.key, s, len))
        return &t->line;
    size_t i = 0;
    while (i < total && (unsigned char)full[i] < 128 && full[i] != '\t')
        i++;
    if (i == total && direction != BIDI_RIGHT)
        return NULL;
    if (!clipped) {
        for (i = 0; i < SDL_arraysize(t->recent); ++i) {
            BidiLine *slot = &t->recent[i];
            if (slot->len == len && !memcmp(slot->key, s, len)) {
                BidiLine hit = *slot;
                t->layout_bytes -= layout_size(slot);
                *slot = (BidiLine){0};
                remember_line(t);
                t->line = hit;
                ++t->layout_hits;
                return &t->line;
            }
        }
    }
    BidiLine line = {0};
    if (!bidi_resolve_context(&line, full, total, start, len, direction))
        return NULL;
    /* Advance tabs from the paragraph's leading edge without expanding the
       UTF-8 bytes. Cursor stops and syntax spans still refer to the source. */
    for (i = 0; i < line.count; i++) {
        BidiRun *p = &line.runs[line.rtl ? line.count - 1 - i : i];
        if (p->hidden)
            continue;
        if (p->tab) {
            float grid = (float)t->tab_width * (float)t->space_width;
            p->width = grid - SDL_fmodf(line.width, grid);
        } else if (p->emoji && emoji_texture(t, s + p->start, p->end - p->start, p->emoji))
            p->width = (float)TTF_GetFontHeight(t->primary);
        else {
            p->emoji = 0;
            TextRun *run = piece_run(t, s, p);
            if (!run) {
                bidi_clear(&line);
                return NULL;
            }
            p->width = (float)run->width;
        }
        line.width += p->width;
    }
    float x = 0;
    for (i = 0; i < line.count; ++i) {
        line.runs[i].x = x;
        x += line.runs[i].width;
    }
    if (clipped) {
        bidi_clear(&t->clipped);
        t->clipped = line;
        return &t->clipped;
    }
    remember_line(t);
    t->line = line;
    return &t->line;
}
const BidiLine *text_layout(TextRenderer *t, const char *s, size_t len) {
    if (!s || !len)
        return NULL;
    if (t->windowed && t->clipped.len == len && !memcmp(t->clipped.key, s, len))
        return &t->clipped;
    return layout_window(t, s, len, s, len, 0, false, BIDI_AUTO);
}
const BidiLine *text_window(TextRenderer *t, const char *s, size_t len, const char *full,
                            size_t total, size_t start) {
    return text_window_direction(t, s, len, full, total, start, BIDI_AUTO);
}
const BidiLine *text_window_direction(TextRenderer *t, const char *s, size_t len, const char *full,
                                      size_t total, size_t start, BidiBase direction) {
    t->windowed = false;
    if (!full || !s || !len || total > BIDI_CONTEXT_LIMIT || start > total || len > total - start ||
        memcmp(full + start, s, len))
        return NULL;
    /* Equal visible bytes can have opposite directions. The single-entry
       cache compares the complete bounded paragraph and clipping interval. */
    if (t->context && t->context_direction == direction && total == t->context_len &&
        start == t->context_start && len == t->clipped.len && !memcmp(full, t->context, total)) {
        t->window_hits++;
        t->windowed = true;
        return &t->clipped;
    }
    if (!layout_window(t, s, len, full, total, start, true, direction))
        return NULL;
    free(t->context);
    t->context = malloc(total);
    if (t->context)
        memcpy(t->context, full, total);
    t->context_direction = direction;
    t->context_start = start;
    t->context_len = total;
    t->windowed = true;
    return &t->clipped;
}
void text_finish_window(TextRenderer *t) { t->windowed = false; }
TextRun *text_run(TextRenderer *t, const char *s, size_t len) {
    const BidiLine *line = text_layout(t, s, len);
    if (line && line->count == 1)
        return piece_run(t, s, &line->runs[0]);
    return get_run(t, s, len, false, NULL);
}
float text_piece_position(TextRenderer *t, const char *s, const BidiRun *p, size_t offset) {
    if (offset <= p->start)
        return p->x + (p->rtl ? p->width : 0);
    if (offset >= p->end)
        return p->x + (p->rtl ? 0 : p->width);
    if (p->hidden || p->emoji)
        return p->x;
    return p->x +
           run_position(t, piece_run(t, s, p), s + p->start, p->end - p->start, offset - p->start);
}
float text_position(TextRenderer *t, const char *s, size_t len, size_t offset) {
    if (!len)
        return 0;
    if (offset > len)
        offset = len;
    const BidiLine *line = text_layout(t, s, len);
    if (line) {
        /* At a direction change use the leading edge of the following logical run. */
        for (size_t i = 0; i < line->count; i++) {
            const BidiRun *p = &line->runs[i];
            if (offset >= p->start && (offset < p->end || (offset == len && p->end == len)))
                return text_piece_position(t, s, p, offset);
        }
    }
    return run_position(t, get_run(t, s, len, false, NULL), s, len, offset);
}
float text_width(TextRenderer *t, const char *s, size_t len) {
    const BidiLine *line = text_layout(t, s, len);
    if (line)
        return line->width;
    return run_position(t, get_run(t, s, len, false, NULL), s, len, len);
}
bool text_draw_piece(TextRenderer *t, const char *s, const BidiRun *p, SDL_Color color, float x,
                     float y) {
    if (p->hidden || p->tab)
        return true;
    if (p->emoji) {
        SDL_Texture *img = emoji_texture(t, s + p->start, p->end - p->start, p->emoji);
        SDL_FRect box = {x + p->x, y, p->width, p->width};
        return img && SDL_RenderTexture(t->renderer, img, NULL, &box);
    }
    return draw_run(t, piece_run(t, s, p), color, x + p->x, y);
}
bool text_draw(TextRenderer *t, const char *s, SDL_Color color, float x, float y) {
    size_t len = strlen(s);
    if (!len)
        return true;
    const BidiLine *line = text_layout(t, s, len);
    if (!line)
        return draw_run(t, get_run(t, s, len, false, NULL), color, x, y);
    SDL_Rect clip;
    bool clipped = SDL_RenderClipEnabled(t->renderer) && SDL_GetRenderClipRect(t->renderer, &clip);
    float bleed = (float)TTF_GetFontHeight(t->primary);
    for (size_t i = 0; i < line->count; i++) {
        const BidiRun *run = &line->runs[i];
        float left = x + run->x;
        if (clipped && (left + run->width + bleed < (float)clip.x ||
                        left - bleed > (float)clip.x + (float)clip.w)) {
            t->culled++;
            continue;
        }
        if (!text_draw_piece(t, s, run, color, x, y))
            return false;
    }
    return true;
}
