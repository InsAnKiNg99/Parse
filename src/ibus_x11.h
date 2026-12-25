#ifndef PARSE_IBUS_X11_H
#define PARSE_IBUS_X11_H
#include <SDL3/SDL.h>
typedef struct ParseIBus ParseIBus;
ParseIBus *parse_ibus_open(SDL_Window *window);
void parse_ibus_pump(ParseIBus *im);
void parse_ibus_caret(ParseIBus *im, SDL_Rect area);
SDL_Event *parse_ibus_take(ParseIBus *im, SDL_Event *event);
void parse_ibus_close(ParseIBus *im);
#endif
