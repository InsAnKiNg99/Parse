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
    const char *rtl = "پاکستان";
    size_t n = strlen(rtl);
    TextRun *run = text_run(&t, rtl, n);
    CHECK(run && run->rtl && run->width > 0);
    CHECK(text_position(&t, rtl, n, 0) > text_position(&t, rtl, n, 2));
    CHECK(text_position(&t, rtl, n, n) == 0);
    const char *mixed = "Parse שלום";
    run = text_run(&t, mixed, strlen(mixed));
    CHECK(run && !run->rtl);
    CHECK(text_draw(&t, mixed, white, 0, 0));
    if (t.software)
        CHECK(t.bitmap_bytes && t.bitmap_bytes <= SOFTWARE_BYTES);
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
