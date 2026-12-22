# Extension API

## Scheme

`buffer-text` returns the current document.
`insert-text!` inserts a string.
`set-option!` takes a setting name (symbol or string) and a value.
`define-key!` maps a sequence to a registered command name.
`register-command!` takes name, documentation and one-string-argument procedure.
`execute-command` accepts a command and optional string argument.

The interpreter and registered callbacks live on the main thread; always treat configuration and scripts as trusted code. There is no permission sandbox. Script evaluation can block the UI.

## Native C SDK

Include `parse/extension.h`, implement `int parse_extension_init(const ParseExtensionApi *api)`, check ABI version and struct size, register commands through the supplied interface. Zero means success. Code executed through libtcc has the same privileges and address-space access as Parse.

This experimental interface targets libtcc 0.9.27's two-argument relocation API. Configure a trusted shared library via PARSE_LIBTCC, its runtime root via PARSE_TCC_ROOT (if required), and SDK include directory via PARSE_SDK (defaults to ./include). Run `M-x compile-trusted-extension yes` only on reviewed code. Runtime ABI compatibility with other versions is not claimed. No hot-unload while callbacks may exist.
