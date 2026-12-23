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
    add_font(t, "C:/Windows/Fonts/msyh.ttc", size);
#else
    add_font(t, "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", size);
    add_font(t, "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc", size);
    add_font(t, "/usr/share/fonts/truetype/noto/NotoSansDevanagari-Regular.ttf", size);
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

static void clear_engine(TextRenderer *t) {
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
    const char *driver = SDL_GetRendererName(renderer);
    t->software = driver && !strcmp(driver, "software");
    if (!t->primary)
        return;
    if (t->emoji_font && TTF_FontIsScalable(t->emoji_font))
        TTF_SetFontSize(t->emoji_font, size);
    for (size_t i = 0; i < t->count; i++)
        TTF_SetFontSize(t->fallbacks[i], size);
    TTF_SetFontSize(t->primary, size);
    SDL_PropertiesID props = SDL_CreateProperties();
    if (!props)
        return;
    if (SDL_SetPointerProperty(props, TTF_PROP_RENDERER_TEXT_ENGINE_RENDERER, renderer) &&
        SDL_SetNumberProperty(props, TTF_PROP_RENDERER_TEXT_ENGINE_ATLAS_TEXTURE_SIZE, 512))
        t->engine = TTF_CreateRendererTextEngineWithProperties(props);
    SDL_DestroyProperties(props);
}

/* Only shape single-script RTL runs here. Mixed text needs a full bidi resolver. */
static const char *rtl_script(const char *s, size_t n) {
    const char *script = NULL;
    for (size_t i = 0; i < n;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t k =
            utf8proc_iterate((const utf8proc_uint8_t *)s + i, (utf8proc_ssize_t)(n - i), &cp);
        if (k <= 0)
            return NULL;
        i += (size_t)k;
        if (cp >= 0x10000)
            return NULL;
        int c = utf8proc_get_property(cp)->bidi_class;
        if (c == UTF8PROC_BIDI_CLASS_L || c == UTF8PROC_BIDI_CLASS_EN ||
            c == UTF8PROC_BIDI_CLASS_AN)
            return NULL;
        if (c != UTF8PROC_BIDI_CLASS_R && c != UTF8PROC_BIDI_CLASS_AL)
            continue;
        const char *next = cp >= 0x590 && cp <= 0x5ff ? "Hebr"
                           : ((cp >= 0x600 && cp <= 0x6ff) || (cp >= 0x750 && cp <= 0x77f) ||
                              (cp >= 0x870 && cp <= 0x8ff))
                               ? "Arab"
                               : NULL;
        if (!next || (script && strcmp(script, next)))
            return NULL;
        script = next;
    }
    return script;
}

static bool covers(TTF_Font *font, const char *str, size_t len) {
    for (size_t i = 0; i < len;) {
        utf8proc_int32_t cp;
        utf8proc_ssize_t n =
            utf8proc_iterate((const utf8proc_uint8_t *)str + i, (utf8proc_ssize_t)(len - i), &cp);
        if (n <= 0 || !TTF_FontHasGlyph(font, (Uint32)cp))
            return false;
        i += (size_t)n;
    }
    return true;
}

TextRun *text_run(TextRenderer *t, const char *str, size_t len) {
    if (!t->engine || !len || len > TEXT_BYTES)
        return NULL;
    TextRun *slot = &t->slots[0];
    for (size_t i = 0; i < TEXT_SLOTS; i++) {
        TextRun *run = &t->slots[i];
        if (run->len == len && !memcmp(run->text->text, str, len)) {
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
    const char *script = rtl_script(str, len);
    TTF_Font *font = t->primary;
    /* Keep joining letters in one shaping run when a fallback covers the line. */
    if (script && !covers(font, str, len))
        for (size_t i = 0; i < t->count; i++)
            if (covers(t->fallbacks[i], str, len)) {
                font = t->fallbacks[i];
                break;
            }
    TTF_Text *text = TTF_CreateText(t->engine, font, str, len);
    if (!text)
        return NULL;
    bool rtl = script && TTF_SetTextScript(text, TTF_StringToTag(script)) &&
               TTF_SetTextDirection(text, TTF_DIRECTION_RTL);
    int w = 0, h = 0;
    if (!TTF_GetTextSize(text, &w, &h)) {
        TTF_DestroyText(text);
        return NULL;
    }
    *slot = (TextRun){.text = text, .len = len, .age = ++t->clock, .width = w, .rtl = rtl};
    t->bytes += len;
    return slot;
}

static float run_position(TextRenderer *t, const char *str, size_t len, size_t offset) {
    if (!len)
        return 0;
    TextRun *run = text_run(t, str, len);
    if (run && run->rtl) {
        if (!offset)
            return (float)run->width;
        if (offset >= len)
            return 0;
        TTF_SubString sub;
        if (TTF_GetTextSubString(run->text, (int)offset, &sub) && sub.length > 0 &&
            sub.rect.w > 0) {
            float part = ((float)offset - (float)sub.offset) / (float)sub.length;
            return (float)sub.rect.x + (1 - part) * (float)sub.rect.w;
        }
    }
    if (!offset)
        return 0;
    if (run && offset >= len)
        return (float)run->width;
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

static bool draw_span(TextRenderer *t, const char *s, size_t len, SDL_Color color, float x,
                      float y) {
    if (!len)
        return true;
    TextRun *run = text_run(t, s, len);
    if (!run)
        return false;
    if (!(t->software && !run->rtl && software_blit(t, run, color, x, y))) {
        if (!TTF_SetTextColor(run->text, color.r, color.g, color.b, color.a) ||
            !TTF_DrawRendererText(run->text, x, y))
            return false;
    }
    t->draws++;
    return true;
}

static float span_width(TextRenderer *t, const char *s, size_t n) {
    TextRun *run = text_run(t, s, n);
    return run ? (float)run->width : run_position(t, s, n, n);
}

/* Measurement, hit testing and rendering split the same byte ranges. */
static float layout_text(TextRenderer *t, const char *s, size_t len, size_t offset,
                         const SDL_Color *color, float x, float y) {
    if (!len)
        return 0;
    size_t start = 0;
    float advance = 0;
    for (size_t i = 0; i < len;) {
        const char *lead = memchr(s + i, 0xf0, len - i);
        if (!lead)
            break;
        i = (size_t)(lead - s);
        utf8proc_int32_t cp;
        utf8proc_ssize_t n = utf8proc_iterate((const utf8proc_uint8_t *)lead,
                                              (utf8proc_ssize_t)SDL_min(len - i, 4u), &cp);
        if (n <= 0 || (size_t)n > len - i)
            break;
        size_t at = i;
        i += (size_t)n;
        int cls = utf8proc_get_property(cp)->boundclass;
        if (cls != UTF8PROC_BOUNDCLASS_EXTENDED_PICTOGRAPHIC &&
            cls != UTF8PROC_BOUNDCLASS_REGIONAL_INDICATOR)
            continue;
        utf8proc_int32_t prev = cp, state = 0;
        while (i < len) {
            utf8proc_int32_t next;
            utf8proc_ssize_t k = utf8proc_iterate((const utf8proc_uint8_t *)s + i,
                                                  (utf8proc_ssize_t)SDL_min(len - i, 4u), &next);
            if (k <= 0 || utf8proc_grapheme_break_stateful(prev, next, &state))
                break;
            prev = next;
            i += (size_t)k;
        }
        SDL_Texture *img = emoji_texture(t, lead, i - at, (Uint32)cp);
        if (!img)
            continue;
        if (offset < at && !color)
            return advance + run_position(t, s + start, at - start, offset - start);
        if (color && !draw_span(t, s + start, at - start, *color, x + advance, y))
            return -1;
        advance += span_width(t, s + start, at - start);
        if (offset < i)
            return advance;
        float height = (float)TTF_GetFontHeight(t->primary);
        SDL_FRect box = {x + advance, y, height, height};
        if (color && !SDL_RenderTexture(t->renderer, img, NULL, &box))
            return -1;
        advance += height;
        start = i;
    }
    if (color)
        return draw_span(t, s + start, len - start, *color, x + advance, y) ? advance : -1;
    if (start && offset == len)
        return advance + span_width(t, s + start, len - start);
    return advance + run_position(t, s + start, len - start, offset - start);
}

float text_position(TextRenderer *t, const char *s, size_t len, size_t offset) {
    return layout_text(t, s, len, SDL_min(offset, len), NULL, 0, 0);
}
float text_width(TextRenderer *t, const char *s, size_t len) {
    if (!len)
        return 0;
    TextRun *run = text_run(t, s, len);
    if (run && run->rtl)
        return (float)run->width;
    return text_position(t, s, len, len);
}
bool text_draw(TextRenderer *t, const char *s, SDL_Color color, float x, float y) {
    size_t n = strlen(s);
    return layout_text(t, s, n, n, &color, x, y) >= 0;
}
