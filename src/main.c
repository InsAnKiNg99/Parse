#include "parse/config.h"
#include "parse/editor.h"
#include "parse/package.h"
#include "parse/platform.h"
#ifdef PARSE_HAVE_SCHEME
#include "parse/scheme.h"
#endif
#ifdef PARSE_HAVE_GUI
#include "parse/gui.h"
#include <SDL3/SDL.h>
#endif
#include <string.h>
static void usage(void) {
    puts("Parse " PARSE_VERSION
         "\nUsage: parse [--software] [--portable] [--config settings.toml] [--init "
         "trusted.scm] "
         "[--session file] [file ...]\n       parse "
         "--eval '(+ 1 2)' | --package-plan INDEX NAME | --diagnostics | --version | --help");
}
static int run_editor(int argc, char **argv) {
    ParseEditor e;
    ParseStatus r = parse_editor_init(&e);
    if (r) {
        fprintf(stderr, "%s\n", parse_status_string(r));
        return 1;
    }
    bool software = false, smoke = false, headless = false;
    int rc = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--help")) {
            usage();
            headless = true;
        } else if (!strcmp(a, "--version")) {
            puts("Parse " PARSE_VERSION);
            headless = true;
        } else if (!strcmp(a, "--diagnostics")) {
            printf("Parse " PARSE_VERSION "\nC17 core: enabled\nUnicode: utf8proc\n");
#ifdef PARSE_HAVE_SYNTAX
            puts("Tree-sitter: c, python, javascript, json, go, rust, toml, html, css, lua");
#endif
#ifdef PARSE_HAVE_SCHEME
            puts("s7 Scheme: enabled");
#else
            puts("s7 Scheme: disabled");
#endif
#ifdef PARSE_HAVE_GUI
            puts("SDL3 GUI: enabled");
#ifdef PARSE_HAVE_IBUS
            puts("X11 IBus: available with PARSE_IBUS=1 XMODIFIERS=@im=none");
#endif
#ifdef PARSE_HAVE_TTF
            puts("Text layout: SDL3_ttf and FriBidi");
#endif
            if (e.portable_settings.data)
                printf("Portable settings: %s\n", e.portable_settings.data);
#else
            puts("SDL3 GUI: unavailable (headless build)");
#endif
            headless = true;
        } else if (!strcmp(a, "--package-plan")) {
            if (i + 2 >= argc) {
                rc = 2;
                break;
            }
            ParseString plan = {0};
            r = parse_package_plan(argv[i + 1], argv[i + 2], &plan);
            if (!r)
                fputs(plan.data, stdout);
            else
                fprintf(stderr, "Package plan: %s\n", parse_status_string(r));
            i += 2;
            headless = true;
            parse_string_destroy(&plan);
            if (r) {
                rc = 1;
                break;
            }
        } else if (!strcmp(a, "--portable")) {
#ifdef PARSE_HAVE_GUI
            r = parse_config_portable(&e, SDL_GetBasePath());
#else
            r = PARSE_UNSUPPORTED;
#endif
            if (r) {
                fprintf(stderr, "Portable settings: %s\n", parse_status_string(r));
                rc = 1;
                break;
            }
        } else if (!strcmp(a, "--session")) {
            if (++i >= argc) {
                rc = 2;
                break;
            }
            r = parse_editor_command(&e, "restore-session", argv[i]);
            if (r) {
                fprintf(stderr, "Session: %s\n", parse_status_string(r));
                rc = 1;
                break;
            }
        } else if (!strcmp(a, "--config")) {
            if (++i >= argc) {
                rc = 2;
                break;
            }
            r = parse_config_load(&e, argv[i]);
            if (r) {
                fprintf(stderr, "Config: %s\n", parse_status_string(r));
                rc = 1;
                break;
            }
        } else if (!strcmp(a, "--software"))
            software = true;
        else if (!strcmp(a, "--smoke-test"))
            smoke = true;
        else if (!strcmp(a, "--eval") || !strcmp(a, "--init")) {
            bool init = !strcmp(a, "--init");
            if (++i >= argc) {
                rc = 2;
                break;
            }
#ifdef PARSE_HAVE_SCHEME
            ParseString input = {0}, result = {0};
            if (init)
                r = parse_read_file(argv[i], &input);
            else
                r = parse_string_set(&input, argv[i], strlen(argv[i]));
            if (!r && !parse_utf8_valid(input.data, input.len))
                r = PARSE_INVALID;
            if (!r)
                r = parse_scheme_eval(&e, input.data, &result);
            if (r && !result.len)
                fprintf(stderr, "Scheme input: %s\n", parse_status_string(r));
            if (result.data && (!init || r))
                puts(result.data);
            parse_string_destroy(&result);
            parse_string_destroy(&input);
            if (r) {
                rc = 1;
                break;
            }
#else
            (void)init;
            fprintf(stderr, "Scheme is disabled\n");
            rc = 1;
            break;
#endif
            if (!init)
                headless = true;
        } else if (a[0] == '-') {
            fprintf(stderr, "Unknown option: %s\n", a);
            rc = 2;
            break;
        } else {
            r = parse_editor_new(&e, a);
            if (r) {
                fprintf(stderr, "%s: %s\n", a, parse_status_string(r));
                rc = 1;
                break;
            }
        }
    }
    if (!headless && !rc) {
#ifdef PARSE_HAVE_GUI
        rc = parse_gui_run(&e, software, smoke);
#else
        (void)software;
        (void)smoke;
        fprintf(stderr, "SDL3 GUI unavailable; configure with SDL3 installed.\n");
        rc = 1;
#endif
    }
#ifdef PARSE_HAVE_SCHEME
    parse_scheme_destroy(&e);
#endif
    parse_editor_destroy(&e);
    return rc;
}

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
/* The Windows narrow CRT entry point loses characters outside the system code page. */
int wmain(int argc, wchar_t **wide_args) {
    char **args = parse_alloc(((size_t)argc + 1) * sizeof *args);
    if (!args)
        return 1;
    int count = 0;
    while (count < argc) {
        int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_args[count], -1, NULL, 0,
                                    NULL, NULL);
        if (n <= 0)
            break;
        char *arg = parse_alloc((size_t)n);
        if (!arg || !WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, wide_args[count], -1, arg,
                                         n, NULL, NULL)) {
            parse_free(arg);
            break;
        }
        args[count++] = arg;
    }
    args[count] = NULL;
    int code = count == argc ? run_editor(argc, args) : 1;
    for (int i = 0; i < count; i++)
        parse_free(args[i]);
    parse_free(args);
    return code;
}
#else
#include <locale.h>
int main(int argc, char **argv) {
    /* Keep XIM character conversion in the desktop locale after SDL startup.
       Leave LC_NUMERIC unchanged for Scheme and TOML. */
    setlocale(LC_CTYPE, "");
    return run_editor(argc, argv);
}
#endif
