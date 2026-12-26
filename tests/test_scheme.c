#include "parse/platform.h"
#include "parse/scheme.h"
#include <string.h>
#define CHECK(x)                                                                                   \
    do {                                                                                           \
        if (!(x)) {                                                                                \
            fprintf(stderr, "line %d: %s\n", __LINE__, #x);                                        \
            return 1;                                                                              \
        }                                                                                          \
    } while (0)
int main(void) {
    ParseEditor e;
    ParseString out = {0};
    CHECK(parse_editor_init(&e) == PARSE_OK);
    CHECK(parse_scheme_eval(&e, "(+ 20 22)", &out) == PARSE_OK && !strcmp(out.data, "42"));
    CHECK(parse_scheme_eval(&e, "(set-option! 'line-numbers 'relative) (insert-text! \"hi\")",
                            &out) == PARSE_OK);
    CHECK(e.numbers == PARSE_NUMBERS_RELATIVE &&
          parse_buffer_size(parse_editor_view(&e)->buffer) == 2);
    CHECK(parse_scheme_eval(
              &e,
              "(register-command! 'greet \"Insert greeting\" (lambda (arg) (insert-text! arg)))",
              &out) == PARSE_OK);
    CHECK(parse_editor_command(&e, "greet", "!") == PARSE_OK);
    CHECK(parse_buffer_size(parse_editor_view(&e)->buffer) == 3);
    CHECK(parse_scheme_eval(&e, "(error 'test \"expected error\")", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e, "(+ 1 2)", &out) == PARSE_OK && !strcmp(out.data, "3"));
    CHECK(parse_scheme_eval(&e, "(get-option 'line-numbers)", &out) == PARSE_OK &&
          !strcmp(out.data, "\"relative\""));
    CHECK(parse_scheme_eval(&e, "(+ 1 (get-option 'font-size))", &out) == PARSE_OK &&
          !strcmp(out.data, "17"));
    CHECK(parse_scheme_eval(&e,
                            "(set-option! 'color-accent \"#1122FF\") (get-option 'color-accent)",
                            &out) == PARSE_OK &&
          !strcmp(out.data, "\"#1122ff\""));
    CHECK(parse_scheme_eval(&e, "(get-option 'missing)", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e,
                            "(define saved-path #f) "
                            "(register-command! 'note-save \"Remember path\" (lambda (path) (set! "
                            "saved-path path))) "
                            "(after-save! 'note-save)",
                            &out) == PARSE_OK);
    CHECK(parse_editor_command(&e, "save-buffer", "scheme-save.txt") == PARSE_OK);
    CHECK(parse_scheme_eval(&e, "saved-path", &out) == PARSE_OK &&
          !strcmp(out.data, "\"scheme-save.txt\""));
    CHECK(parse_read_file("scheme-save.txt", &out) == PARSE_OK && !strcmp(out.data, "hi!"));
    CHECK(parse_scheme_eval(&e, "(after-save! #f)", &out) == PARSE_OK && !e.after_save.len);
    CHECK(parse_scheme_eval(&e,
                            "(set-option! 'mode 'scheme) (define-mode-key! 'scheme \"C-j\" 'greet) "
                            "(get-option 'mode)",
                            &out) == PARSE_OK &&
          !strcmp(out.data, "\"scheme\""));
    const char *command = NULL;
    bool handled = false;
    CHECK(parse_editor_key(&e, "C-j", &handled, &command) == PARSE_OK && handled &&
          !strcmp(command, "greet"));
    CHECK(parse_editor_new(&e, NULL) == PARSE_OK);
    CHECK(!strcmp(parse_buffer_mode(parse_editor_view(&e)->buffer), "text"));
    CHECK(parse_editor_key(&e, "C-j", &handled, &command) == PARSE_OK && !handled && !command);
    size_t count = e.buffers.len;
    CHECK(parse_scheme_eval(&e, "(execute-command 'new-buffer 123)", &out) == PARSE_INVALID);
    CHECK(e.buffers.len == count);
    CHECK(!parse_scheme_eval(
              &e, "(insert-text! \"é👩‍💻\") (select-bytes! 3 0) (selection-text)", &out) &&
          !strcmp(out.data, "\"é\""));
    CHECK(
        !parse_scheme_eval(&e, "(list (selection-range) (line-bounds) (buffer-slice 3 14))", &out));
    CHECK(!strcmp(out.data, "((0 3) (0 14) \"👩‍💻\")"));
    CHECK(parse_scheme_eval(&e, "(buffer-slice 1 3)", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e, "(buffer-slice 3 0)", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e, "(select-bytes! 1 3)", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e, "(select-bytes! 3 7)", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e, "(select-bytes! 0 -1)", &out) == PARSE_INVALID);
    CHECK(parse_scheme_eval(&e, "(select-bytes! 0 500)", &out) == PARSE_INVALID);
    CHECK(!parse_scheme_eval(&e, "(point-byte)", &out) && !strcmp(out.data, "0"));
    CHECK(!parse_scheme_eval(&e, "(insert-text! \"A\") (buffer-text)", &out) &&
          !strcmp(out.data, "\"A👩‍💻\""));
    CHECK(!parse_scheme_eval(&e, "(execute-command 'undo) (buffer-text)", &out) &&
          !strcmp(out.data, "\"é👩‍💻\""));
    CHECK(!parse_scheme_eval(&e, "(syntax-node)", &out) && !strcmp(out.data, "#f"));
    CHECK(!parse_scheme_eval(
        &e,
        "(define events \"\") "
        "(register-command! 'opened \"Open\" (lambda (f) (set! events (string-append events "
        "\"o\")))) "
        "(register-command! 'prepare \"Prep\" (lambda (f) (replace-bytes! 0 1 \"!\"))) "
        "(register-command! 'saved \"Saved\" (lambda (f) (set! events (string-append events "
        "\"s\")))) "
        "(add-hook! 'after-open 'opened) (add-hook! 'after-open 'opened) "
        "(add-hook! 'before-save 'prepare) (add-hook! 'after-save 'saved)",
        &out));
    CHECK(!parse_write_file("hook-file.txt", "x", 1));
    CHECK(!parse_editor_new(&e, "hook-file.txt"));
    CHECK(!parse_editor_command(&e, "save-buffer", NULL));
    CHECK(!parse_scheme_eval(&e, "(list events (line-number) (buffer-size) (buffer-modified?))",
                             &out));
    CHECK(!strcmp(out.data, "(\"os\" 1 1 #f)"));
    CHECK(!parse_read_file("hook-file.txt", &out) && !strcmp(out.data, "!"));
    CHECK(!parse_scheme_eval(
        &e, "(remove-hook! 'before-save 'prepare) (add-hook! 'before-save 'save-buffer)", &out));
    CHECK(!parse_editor_insert(&e, "b", 1));
    CHECK(parse_editor_command(&e, "save-buffer", NULL) == PARSE_CONFLICT);
    CHECK(!parse_read_file("hook-file.txt", &out) && !strcmp(out.data, "!"));
    CHECK(!parse_scheme_eval(&e, "(remove-hook! 'before-save 'save-buffer)", &out));
    CHECK(parse_scheme_eval(&e, "(add-hook! 'bad 'saved)", &out) == PARSE_INVALID);
    CHECK(!parse_scheme_eval(
        &e,
        "(register-command! 'refuse \"Reject save\" (lambda (path) (error 'test \"stop\"))) "
        "(add-hook! 'before-save 'refuse)",
        &out));
    CHECK(parse_scheme_eval(&e, "(execute-command 'save-buffer)", &out) == PARSE_INVALID);
    CHECK(!e.running_after_save && !parse_read_file("hook-file.txt", &out) &&
          !strcmp(out.data, "!"));
    CHECK(!parse_scheme_eval(&e, "(remove-hook! 'before-save 'refuse)", &out));
    CHECK(!parse_editor_command(&e, "save-buffer", NULL));
    remove("hook-file.txt");
    remove("scheme-save.txt");
    parse_string_destroy(&out);
    parse_scheme_destroy(&e);
    parse_editor_destroy(&e);
    puts("Scheme integration tests passed");
    return 0;
}
