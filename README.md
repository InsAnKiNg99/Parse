<h1 align="center"><img src="assets/parse.png" width="54" height="54" align="absmiddle" alt=""> Parse</h1>

<h3 align="center">Type the command. Keep your hands on the keyboard.</h3>

Parse is a lightweight, native code editor for **Windows and Linux**. Press **Alt+X** and type what you want to do, from `find file` to `split window right`. When you find yourself repeating the same edit, turn it into a command with a few lines of Scheme.

[**Download for Windows**](https://github.com/InsAnKiNg99/Parse/releases/download/v0.3.1-pre.1/parse-windows-x86_64-portable.zip) · [**Download for Linux**](https://github.com/InsAnKiNg99/Parse/releases/download/v0.3.1-pre.1/parse-linux-x86_64.tar.gz) · [Quickstart](#quickstart) · [Keyboard guide](docs/shortcuts.md) · [Build from source](GUIDE.md#build)

![Parse splits a Lua script and a TOML file into panes, finds text, expands a syntax selection, zooms and switches themes](docs/parse-demo.gif)

<p align="center"><a href="https://github.com/InsAnKiNg99/Parse/actions/workflows/ci.yml"><img src="https://github.com/InsAnKiNg99/Parse/actions/workflows/ci.yml/badge.svg?branch=main" alt="C17 build and tests"></a> <a href="https://github.com/InsAnKiNg99/Parse/blob/main/LICENSE"><img src="https://img.shields.io/github/license/InsAnKiNg99/Parse" alt="MIT license"></a></p>

## Try it on a real project

| Start with | What happens |
|---|---|
| `Ctrl+O`, type part of a folder, `Tab` | Complete a path from your current file. Press Enter to open it or Ctrl+Enter to create a file. |
| `Alt+X` → `split window right` | Keep the code and its test side by side. Switch panes with F6. |
| `F7` or `Shift+F7` | Jump between definitions in the current file. Use Ctrl+Shift+M to select the enclosing definition. |
| `F4` or `Shift+F4` | Visit syntax problems while you type, including missing tokens. |
| `Alt+X` → `run buffer` | Run saved C code using an installed TinyCC, GCC or Clang. [Compiler setup](GUIDE.md#running-c). |
| `Alt+X` → `expand syntax selection` | Grow your selection from an expression to the surrounding block with Tree-sitter. |
| `Ctrl+Shift+H`, then `Alt+R` | Replace a regex across a file. Undo the entire change in one step. |
| `Alt+X` → `save session` | Save your files first, then keep the pane layout and cursor positions for tomorrow. |

Watch the [18-second demo](docs/parse-demo.gif) or explore the [sample project](examples/tour). The editor uses C17, SDL3 and embedded s7 Scheme. It supports accelerated and software rendering, multilingual text, and syntax trees for ten languages.

## Quickstart

**0.3.1 Prerelease 1 is experimental.** Extract it to a fresh, writable folder and keep backups. [Release notes](https://github.com/InsAnKiNg99/Parse/releases/tag/v0.3.1-pre.1) · [Verify signatures](docs/verification.md) · [Known limitations](docs/status.md)

### Windows x86-64

Extract the [portable ZIP](https://github.com/InsAnKiNg99/Parse/releases/download/v0.3.1-pre.1/parse-windows-x86_64-portable.zip) and open `Parse\Parse.cmd`. Or run this in PowerShell to try it in a new temporary folder.

```powershell
$dir = Join-Path $env:TEMP ("Parse-" + [guid]::NewGuid())
$url = "https://github.com/InsAnKiNg99/Parse/releases/download/v0.3.1-pre.1/parse-windows-x86_64-portable.zip"
Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile "$dir.zip" -ErrorAction Stop
Expand-Archive -LiteralPath "$dir.zip" -DestinationPath $dir -ErrorAction Stop
& "$dir\Parse\Parse.cmd"
```

### Linux x86-64 · Debian 13

Run in a desktop terminal. The first command installs the runtime libraries and download tools.

```sh
sudo apt install -y ca-certificates curl libsdl3-0 libsdl3-ttf0 libfribidi0 libpcre2-8-0 libx11-6 libibus-1.0-5 libarchive13t64 libsodium23 libcurl4t64 fonts-dejavu-core &&
dir=$(mktemp -d) && cd "$dir" &&
curl -fL -o parse.tar.gz https://github.com/InsAnKiNg99/Parse/releases/download/v0.3.1-pre.1/parse-linux-x86_64.tar.gz &&
tar -xzf parse.tar.gz && ./bin/parse --portable
```

### Your first edit

Drop a file into Parse. Type a few lines and press **Ctrl+X then Ctrl+S** to save. Prefer **Ctrl+S** to save? Press **F12** once to switch from Classic to Desktop shortcuts. **F1** shows the active keys. Run `Alt+X save-settings` in portable mode to keep your changes.

## See your code in 24 themes

Press **Alt+X**, type `choose theme` and press Enter. Browse with the arrow keys to preview colors on your own file. Enter applies the theme and Esc takes you back.

![Six Parse screenshots showing Monokai, Gruber Darker, Gruvbox, GitHub Light, Rosé Pine Dawn and Catppuccin Latte](docs/themes.png)

[See all 13 dark and 11 light themes](GUIDE.md#choose-a-theme) · [Customize colors, fonts and indentation](GUIDE.md#portable-settings-and-colors)

## Give a repeated edit its own key

Open a scratch buffer, paste this snippet and run `Alt+X eval-buffer`. Now press **F9** to insert a greeting. Change the text or the binding to make it yours. Only evaluate code you trust.

```scheme
(register-command! 'greet "Insert a greeting"
  (lambda (arg) (insert-text! "Hello, world!")))
(define-key! "F9" 'greet)
```

Explore the [extension API](docs/extensions.md), [example scripts](examples), [package guide](docs/packages.md) and [complete manual](GUIDE.md).

[Contribute](CONTRIBUTING.md) · [Report a bug](https://github.com/InsAnKiNg99/Parse/issues) · [Security](SECURITY.md) · [Changelog](CHANGELOG.md) · [MIT license](LICENSE) · [Third-party notices](THIRD_PARTY_NOTICES.md)
