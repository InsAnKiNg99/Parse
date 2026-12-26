#include "text_render.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(c)                                                                                   \
    do {                                                                                           \
        if (!(c)) {                                                                                \
            fprintf(stderr, "failed at %d: %s (%s)\n", __LINE__, #c, SDL_GetError());              \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)

int main(void) {
    CHECK(SDL_Init(SDL_INIT_VIDEO));
    CHECK(TTF_Init());
    SDL_Window *win = SDL_CreateWindow("Text test", 350, 80, SDL_WINDOW_HIDDEN);
    CHECK(win);
    SDL_Renderer *renderer = SDL_CreateRenderer(win, NULL);
    CHECK(renderer);
    TextRenderer t = {0};
    text_open(&t, 18);
    if (!t.primary) {
        fprintf(stderr, "No test font installed\n");
        return 77;
    }
    text_reset(&t, renderer, 18);
    CHECK(t.engine);
    SDL_Color white = {255, 255, 255, 255};
    const char *tabs = " \t\tX";
    CHECK(t.space_width > 0);
    CHECK(text_position(&t, tabs, 4, 2) == (float)t.space_width * 4);
    CHECK(text_position(&t, tabs, 4, 3) == (float)t.space_width * 8);
    CHECK(text_draw(&t, tabs, white, 0, 0));
    text_set_tab_width(&t, 2);
    CHECK(text_position(&t, tabs, 4, 2) == (float)t.space_width * 2);
    CHECK(text_position(&t, tabs, 4, 3) == (float)t.space_width * 4);
    text_set_tab_width(&t, 4);
    const char *isolate = "\xe2\x81\xa7שלום\xe2\x81\xa9 abc";
    CHECK(bidi_first_strong(isolate, strlen(isolate)) == BIDI_LEFT);
    CHECK(bidi_first_strong(" 12 اردو", strlen(" 12 اردو")) == BIDI_RIGHT);
    CHECK(bidi_first_strong("\xf0\x9f", 2) == BIDI_AUTO);
    const char *numbers = "123 abc";
    const BidiLine *forced = text_window_direction(&t, numbers, 7, numbers, 7, 0, BIDI_RIGHT);
    CHECK(forced && forced->rtl &&
          text_position(&t, numbers, 7, 0) > text_position(&t, numbers, 7, 4));
    CHECK(!text_window_direction(&t, numbers, 7, numbers, 7, 0, BIDI_LEFT));
    text_finish_window(&t);
    char sample[64];
    for (int i = 0; i < 32; ++i) {
        snprintf(sample, sizeof sample, "%d\tאב  اردو", i);
        CHECK(text_layout(&t, sample, strlen(sample)));
    }
    Uint64 reused = t.layout_hits;
    for (int i = 0; i < 32; ++i) {
        snprintf(sample, sizeof sample, "%d\tאב  اردو", i);
        CHECK(text_draw(&t, sample, white, 0, 0));
    }
    CHECK(t.layout_hits >= reused + 31);
    CHECK(t.layout_bytes && t.layout_bytes <= 256 * 1024);
    const char *rtl = "پاکستان";
    size_t n = strlen(rtl);
    TextRun *run = text_run(&t, rtl, n);
    CHECK(run && run->rtl && run->width > 0);
    CHECK(text_position(&t, rtl, n, 0) > text_position(&t, rtl, n, 2));
    CHECK(text_position(&t, rtl, n, n) == 0);
    /* Lam with fatha and alef is two graphemes, three code points and six bytes. */
    const char *lig = "لَا";
    TextRun *lr = text_run(&t, lig, strlen(lig));
    CHECK(lr);
    TTF_SubString sub;
    if (TTF_GetTextSubString(lr->text, 4, &sub) && sub.offset == 0 && sub.length == 6 &&
        sub.rect.w > 0) {
        float caret = text_position(&t, lig, 6, 4);
        CHECK(SDL_fabsf(caret - (float)lr->width / 2) < 0.1f);
    }
    char *long_line = malloc(80001);
    CHECK(long_line);
    memset(long_line, ' ', 80000);
    memcpy(long_line, "اردو", 8);
    memcpy(long_line + 60000, "123 abc", 7);
    long_line[80000] = 0;
    const BidiLine *window = text_window(&t, long_line + 60000, 7, long_line, 80000, 60000);
    CHECK(window && window->rtl && window->count >= 2);
    CHECK(text_position(&t, "123 abc", 7, 0) > text_position(&t, "123 abc", 7, 4));
    text_finish_window(&t);
    CHECK(!text_layout(&t, "123 abc", 7));
    window = text_window(&t, long_line + 60000, 7, long_line, 80000, 60000);
    CHECK(window && window->rtl && t.window_hits == 1);
    text_finish_window(&t);
    memcpy(long_line, "ab      ", 8);
    CHECK(!text_window(&t, long_line + 60000, 7, long_line, 80000, 60000));
    CHECK(t.window_hits == 1);
    free(long_line);
    /* A shared prefix pointer must not reuse a previously neutral layout
       when the first strong character is beyond the visible slice. */
    const char *prefix = "… אב";
    const BidiLine *neutral = text_layout(&t, prefix, 3);
    CHECK(neutral && !neutral->rtl);
    window = text_window(&t, prefix, 3, prefix, strlen(prefix), 0);
    CHECK(window && window->rtl);
    text_finish_window(&t);
    BidiLine rejected = {0};
    CHECK(!bidi_resolve_window(&rejected, lig, 6, 2, 4));
    CHECK(!bidi_resolve_window(&rejected, lig, 6, 0, 2));
    CHECK(!bidi_resolve_window(&rejected, lig, 6, SIZE_MAX, 2));
    const char *indic = "ਪੰਜਾਬੀ ગુજરાતી தமிழ் ಕನ್ನಡ മലയാളം";
    const BidiLine *scripts = text_layout(&t, indic, strlen(indic));
    CHECK(scripts && scripts->count >= 5 && scripts->runs[0].script &&
          !strcmp(scripts->runs[0].script, "Guru"));
    CHECK(text_draw(&t, indic, white, 0, 0));
    const char *mixed = "Parse שלום";
    run = text_run(&t, mixed, strlen(mixed));
    CHECK(run && !run->rtl);
    CHECK(text_draw(&t, mixed, white, 0, 0));
    SDL_Rect narrow = {0, 0, 60, 60};
    CHECK(SDL_SetRenderClipRect(renderer, &narrow));
    Uint64 before = t.draws;
    CHECK(text_draw(&t, mixed, white, 1000, 0) && t.culled >= 2 && t.draws == before);
    CHECK(SDL_SetRenderClipRect(renderer, NULL));
    CHECK(SDL_SetRenderScale(renderer, 1.5f, 1.5f));
    float wx, wy, rx, ry;
    CHECK(SDL_RenderCoordinatesToWindow(renderer, 74, 31, &wx, &wy));
    CHECK(SDL_RenderCoordinatesFromWindow(renderer, wx, wy, &rx, &ry));
    CHECK(SDL_fabsf(rx - 74) < 0.01f && SDL_fabsf(ry - 31) < 0.01f);
    CHECK(SDL_SetRenderScale(renderer, 1, 1));
    if (t.software)
        CHECK(t.bitmap_bytes && t.bitmap_bytes <= SOFTWARE_BYTES);
    BidiLine invalid = {0};
    CHECK(!bidi_resolve(&invalid, "\xff", 1));
    CHECK(!bidi_resolve(&invalid, "", 0));
    CHECK(!bidi_resolve(&invalid, "a", 32769));
    const BidiLine *line = text_layout(&t, mixed, strlen(mixed));
    CHECK(line && line->count == 2 && !line->rtl && line->runs[1].rtl);
    CHECK(text_position(&t, mixed, strlen(mixed), 6) > text_position(&t, mixed, strlen(mixed), 8));
    CHECK(text_position(&t, mixed, strlen(mixed), strlen(mixed)) == line->runs[1].x);
    const char *urdu = "اردو 123 Parse";
    line = text_layout(&t, urdu, strlen(urdu));
    CHECK(line && line->rtl && line->count >= 3);
    CHECK(line->runs[0].start == (size_t)(strstr(urdu, "Parse") - urdu));
    CHECK(line->runs[line->count - 1].start == 0);
    size_t digit = (size_t)(strstr(urdu, "123") - urdu);
    CHECK(text_position(&t, urdu, strlen(urdu), digit) <
          text_position(&t, urdu, strlen(urdu), digit + 1));
    CHECK(text_draw(&t, urdu, white, 0, 20));
    CHECK(text_draw(&t, "اردو میں لکھیں۔", white, 0, 40));
    const char *isolated = "A \xe2\x81\xa7שלום 42\xe2\x81\xa9 Z";
    line = text_layout(&t, isolated, strlen(isolated));
    CHECK(line && !line->rtl);
    size_t hidden = 0;
    for (size_t i = 0; i < line->count; i++)
        if (line->runs[i].hidden) {
            CHECK(!line->runs[i].width);
            hidden++;
        }
    CHECK(hidden == 2);
    const char *family = "سلام 👨‍👩‍👦 (42)";
    line = text_layout(&t, family, strlen(family));
    CHECK(line && line->rtl);
    const char *begin = strstr(family, "👨");
    for (size_t i = 0; i < line->count; i++) {
        size_t byte = line->runs[i].start;
        CHECK(byte <= (size_t)(begin - family) ||
              byte >= (size_t)(begin - family) + strlen("👨‍👩‍👦"));
    }
    CHECK(text_draw(&t, family, white, 0, 40));
    Uint64 hits = t.hits;
    CHECK(text_draw(&t, mixed, (SDL_Color){10, 20, 30, 255}, 0, 0) && t.hits > hits);
    CHECK(SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255));
    CHECK(SDL_RenderClear(renderer));
    const char emoji[] = "👨‍👩‍👦";
    CHECK(text_draw(&t, emoji, white, 0, 0));
    if (getenv("PARSE_REQUIRE_EMOJI"))
        CHECK(t.emoji[0].texture);
    int height = TTF_GetFontHeight(t.primary);
    if (t.emoji[0].texture) {
        CHECK(text_width(&t, emoji, strlen(emoji)) == (float)height);
        const char composite[] = "پاکستان👨‍👩‍👦";
        CHECK(text_width(&t, composite, strlen(composite)) >=
              (float)height + text_width(&t, rtl, n));
        SDL_Surface *shot = SDL_RenderReadPixels(renderer, NULL);
        CHECK(shot);
        int ink = 0;
        for (int y = 0; y < shot->h; y++)
            for (int x = 0; x < shot->w; x++) {
                Uint8 r, g, b, a;
                CHECK(SDL_ReadSurfacePixel(shot, x, y, &r, &g, &b, &a));
                if (r || g || b) {
                    CHECK(y < height && x < height);
                    ink++;
                }
            }
        CHECK(ink > 0);
        SDL_DestroySurface(shot);
    }
    SDL_RenderPresent(renderer);
    char key[384];
    memset(key, 'a', sizeof key);
    for (int i = 0; i < TEXT_SLOTS * 2; i++) {
        snprintf(key + sizeof key - 6, 6, "%05d", i);
        CHECK(text_run(&t, key, strlen(key)));
        if (i < 64)
            CHECK(text_draw(&t, key, white, 0, 0));
        CHECK(t.bytes <= TEXT_BYTES && t.bitmap_bytes <= SOFTWARE_BYTES);
    }
    text_reset(&t, renderer, 28);
    CHECK(t.engine && !t.bytes && !t.bitmap_bytes && !t.emoji[0].texture);
    CHECK(!t.context && !t.clipped.runs && !t.windowed && !t.layout_bytes);
    CHECK(TTF_GetFontHeight(t.primary) > height);
    CHECK(text_draw(&t, rtl, white, 0, 0));
    SDL_RenderPresent(renderer);
    text_close(&t);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(win);
    TTF_Quit();
    SDL_Quit();
    return 0;
}
