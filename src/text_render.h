#ifndef PARSE_TEXT_RENDER_H
#define PARSE_TEXT_RENDER_H
#include "bidi.h"
#include <SDL3_ttf/SDL_ttf.h>

enum { TEXT_SLOTS = 128, TEXT_BYTES = 32768, TEXT_FONTS = 22, SOFTWARE_BYTES = 4 * 1024 * 1024 };
typedef struct {
    TTF_Text *text;
    size_t len;
    Uint64 age;
    int width;
    bool rtl;
    Uint32 script;
    SDL_Texture *bitmap;
    size_t bitmap_bytes;
    Uint64 bitmap_age;
    SDL_Color bitmap_color;
} TextRun;

enum { EMOJI_SLOTS = 16, EMOJI_KEY = 96 };
typedef struct {
    char key[EMOJI_KEY];
    SDL_Texture *texture;
} Emoji;
typedef struct {
    BidiLine line, clipped;
    /* Cached geometry owns no borrowed textures or TTF_Text pointers. */
    BidiLine recent[48];
    Uint64 layout_hits;
    size_t next_line, layout_bytes;
    int tab_width, space_width;
    char *context;
    size_t context_len, context_start;
    BidiBase context_direction;
    Uint64 window_hits, culled;
    Uint32 attempted_fonts;
    float size;
    SDL_Renderer *renderer;
    bool software, windowed;
    size_t bitmap_bytes;
    Emoji emoji[EMOJI_SLOTS];
    size_t next_emoji;
    TTF_Font *emoji_font;
    bool checked_emoji;
    TTF_Font *primary, *fallbacks[TEXT_FONTS];
    size_t count, bytes;
    TTF_TextEngine *engine;
    TextRun slots[TEXT_SLOTS];
    Uint64 clock, hits, draws;
} TextRenderer;

void text_open(TextRenderer *t, float size);
void text_set_tab_width(TextRenderer *t, int width);
void text_detach(TextRenderer *t);
void text_reset(TextRenderer *t, SDL_Renderer *renderer, float size);
void text_close(TextRenderer *t);
/* Borrowed until the next cache operation. */
TextRun *text_run(TextRenderer *t, const char *str, size_t len);
bool text_draw_piece(TextRenderer *t, const char *s, const BidiRun *p, SDL_Color color, float x,
                     float y);
bool text_draw(TextRenderer *t, const char *str, SDL_Color color, float x, float y);
float text_width(TextRenderer *t, const char *str, size_t len);
float text_position(TextRenderer *t, const char *str, size_t len, size_t offset);
/* A borrowed layout valid until a different non-ASCII line is requested. */
const BidiLine *text_layout(TextRenderer *t, const char *s, size_t len);
const BidiLine *text_window_direction(TextRenderer *t, const char *s, size_t len, const char *full,
                                      size_t total, size_t start, BidiBase direction);
const BidiLine *text_window(TextRenderer *t, const char *s, size_t len, const char *full,
                            size_t total, size_t start);
void text_finish_window(TextRenderer *t);
float text_piece_position(TextRenderer *t, const char *s, const BidiRun *piece, size_t offset);
#endif
