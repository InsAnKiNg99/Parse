#include "text_render.h"
#include <stdio.h>
#include <stdlib.h>
/* Keep benchmark calls active with -DNDEBUG. */
#define REQUIRE(expr)                                                                              \
    do {                                                                                           \
        if (!(expr)) {                                                                             \
            fprintf(stderr, "%s failed (%s)\n", #expr, SDL_GetError());                            \
            exit(EXIT_FAILURE);                                                                    \
        }                                                                                          \
    } while (0)
static SDL_Color foreground = {218, 225, 235, 255};
static char lines[26][96];
static void draw_uncached(TextRenderer *t, const char *s, int y) {
    SDL_Surface *f = TTF_RenderText_Blended(t->primary, s, 0, foreground);
    REQUIRE(f);
    SDL_Texture *p = SDL_CreateTextureFromSurface(t->renderer, f);
    REQUIRE(p);
    SDL_FRect r = {4, (float)y, (float)f->w, (float)f->h};
    REQUIRE(SDL_RenderTexture(t->renderer, p, NULL, &r));
    SDL_DestroyTexture(p);
    SDL_DestroySurface(f);
}
static double bench(TextRenderer *t, int cached) {
    Uint64 start = SDL_GetTicksNS();
    for (int f = 0; f < 60; f++) {
        if (f == 10)
            start = SDL_GetTicksNS();
        REQUIRE(SDL_SetRenderDrawColor(t->renderer, 23, 26, 32, 255));
        REQUIRE(SDL_RenderClear(t->renderer));
        for (int i = 0; i < 26; i++) {
            if (cached)
                REQUIRE(text_draw(t, lines[i], foreground, 4, (float)(i * 25)));
            else
                draw_uncached(t, lines[i], i * 25);
        }
        REQUIRE(SDL_RenderPresent(t->renderer));
    }
    return (double)(SDL_GetTicksNS() - start) / 50000000.0;
}
int main(int argc, char **argv) {
    REQUIRE(SDL_Init(SDL_INIT_VIDEO));
    REQUIRE(TTF_Init());
    SDL_Window *w = SDL_CreateWindow("Measure", 1100, 720, SDL_WINDOW_HIDDEN);
    REQUIRE(w);
    SDL_Renderer *r = SDL_CreateRenderer(w, argc > 1 ? argv[1] : NULL);
    REQUIRE(r);
    printf("driver=%s\n", SDL_GetRendererName(r));
    TextRenderer t = {0};
    text_open(&t, 16);
    REQUIRE(t.primary);
    text_reset(&t, r, 16);
    REQUIRE(t.engine);
    for (int i = 0; i < 26; i++)
        snprintf(lines[i], sizeof lines[i],
                 "%3d  int render_line_%02d(Editor *e, int row) { return row + e->offset; }", i, i);
    for (int i = 0; i < 5; i++) {
        double a = bench(&t, i % 2), b = bench(&t, 1 - i % 2);
        printf("ms/frame uncached=%.3f cached=%.3f\n", i % 2 ? b : a, i % 2 ? a : b);
    }
    printf("hits=%llu bytes=%zu\n", (unsigned long long)t.hits, t.bytes);
    text_close(&t);
    TTF_Quit();
    SDL_DestroyRenderer(r);
    SDL_DestroyWindow(w);
    SDL_Quit();
}
