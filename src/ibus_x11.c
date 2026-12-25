#include "ibus_x11.h"
#include <X11/XKBlib.h>
#include <ibus.h>

/* Direct Unicode transport for X11 desktops whose XIM bridge drops characters
   during compound-text conversion. The editor only handles queued SDL events. */
struct ParseIBus {
    IBusBus *bus;
    IBusInputContext *context;
    SDL_Window *window;
    Window xid;
    Uint32 event;
};

static void post(ParseIBus *im, const char *text, int cursor) {
    SDL_Event *payload = SDL_malloc(sizeof *payload + SDL_strlen(text) + 1);
    if (!payload)
        return;
    char *copy = (char *)(payload + 1);
    SDL_memcpy(copy, text, SDL_strlen(text) + 1);
    if (cursor < 0)
        *payload = (SDL_Event){.text = {.type = SDL_EVENT_TEXT_INPUT, .text = copy}};
    else
        *payload =
            (SDL_Event){.edit = {.type = SDL_EVENT_TEXT_EDITING, .text = copy, .start = cursor}};
    SDL_Event ev = {.user = {.type = im->event, .data1 = payload}};
    if (!SDL_PushEvent(&ev))
        SDL_free(payload);
}
static void commit(IBusInputContext *ctx, IBusText *text, ParseIBus *im) {
    (void)ctx;
    post(im, ibus_text_get_text(text), -1);
}
static void update(IBusInputContext *ctx, IBusText *text, guint cursor, gboolean visible,
                   ParseIBus *im) {
    (void)ctx;
    post(im, visible ? ibus_text_get_text(text) : "", (int)cursor);
}
static void hide(IBusInputContext *ctx, ParseIBus *im) {
    (void)ctx;
    post(im, "", 0);
}
void parse_ibus_pump(ParseIBus *im) {
    if (im)
        for (int i = 0; i < 32 && g_main_context_iteration(NULL, FALSE); i++)
            ;
}
static bool SDLCALL filter(void *data, XEvent *ev) {
    ParseIBus *im = data;
    if (ev->xany.window != im->xid || !ibus_bus_is_connected(im->bus))
        return true;
    if (ev->type == FocusIn)
        ibus_input_context_focus_in(im->context);
    if (ev->type == FocusOut)
        ibus_input_context_focus_out(im->context);
    if (ev->type != KeyPress && ev->type != KeyRelease)
        return true;
    XKeyEvent *key = &ev->xkey;
    KeySym sym;
    unsigned mods;
    if (key->keycode < 8 || key->keycode > 255 ||
        !XkbLookupKeySym(key->display, (KeyCode)key->keycode, key->state, &mods, &sym))
        return true;
    guint state = key->state | (ev->type == KeyRelease ? IBUS_RELEASE_MASK : 0u);
    gboolean used =
        ibus_input_context_process_key_event(im->context, (guint)sym, key->keycode - 8, state);
    /* Keep commits ordered with the next ordinary shortcut in the SDL queue. */
    parse_ibus_pump(im);
    return !used;
}
ParseIBus *parse_ibus_open(SDL_Window *window) {
    if (SDL_strcmp(SDL_GetCurrentVideoDriver(), "x11"))
        return NULL;
    ibus_init();
    ParseIBus *im = SDL_calloc(1, sizeof *im);
    if (!im)
        return NULL;
    im->window = window;
    im->xid = (Window)SDL_GetNumberProperty(SDL_GetWindowProperties(window),
                                            SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    im->event = SDL_RegisterEvents(1);
    im->bus = ibus_bus_new();
    if (im->xid && im->event && im->bus && ibus_bus_is_connected(im->bus))
        im->context = ibus_bus_create_input_context(im->bus, "Parse");
    if (!im->context) {
        parse_ibus_close(im);
        return NULL;
    }
    g_signal_connect(im->context, "commit-text", G_CALLBACK(commit), im);
    g_signal_connect(im->context, "update-preedit-text", G_CALLBACK(update), im);
    g_signal_connect(im->context, "hide-preedit-text", G_CALLBACK(hide), im);
    ibus_input_context_set_capabilities(im->context, IBUS_CAP_FOCUS | IBUS_CAP_PREEDIT_TEXT);
    SDL_SetX11EventHook(filter, im);
    if (SDL_GetKeyboardFocus() == window)
        ibus_input_context_focus_in(im->context);
    return im;
}
void parse_ibus_caret(ParseIBus *im, SDL_Rect area) {
    int x, y;
    if (im && SDL_GetWindowPosition(im->window, &x, &y))
        ibus_input_context_set_cursor_location(im->context, x + area.x, y + area.y, area.w, area.h);
}
SDL_Event *parse_ibus_take(ParseIBus *im, SDL_Event *event) {
    return im && event->type == im->event ? event->user.data1 : NULL;
}
void parse_ibus_close(ParseIBus *im) {
    if (!im)
        return;
    if (im->context) {
        SDL_SetX11EventHook(NULL, NULL);
        g_signal_handlers_disconnect_by_data(im->context, im);
        ibus_input_context_focus_out(im->context);
        g_object_unref(im->context);
        SDL_Event event;
        while (SDL_PeepEvents(&event, 1, SDL_GETEVENT, im->event, im->event) > 0)
            SDL_free(event.user.data1);
    }
    if (im->bus)
        g_object_unref(im->bus);
    SDL_free(im);
}
