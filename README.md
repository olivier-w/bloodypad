# Bloodypad

A notepad for Windows that opens files at once and shows them beautifully. Written in [Blood](https://blood-lang.org).

![A Markdown page, formatted while it is being written](docs/page.png)

Drop files on the window, pass them on the command line, or press **Ctrl+P** and type a few letters: the page behind the list shows each file as you move over it. A second start hands its files to the window that is already open; `--new-window` starts another.

Markdown is shown formatted while you write it. The marks of a line appear when the caret is in it. Code is colored, everything else is plain text. Text can be UTF-8, UTF-16 or Windows-1252, and is saved the way it was found.

![Opening a file by name, with the page behind the list showing it](docs/open.png)

It starts out dark. Ctrl+Shift+L, or the button in the lower right corner, switches to light.

## Build

Needs Blood 0.0.26, LLVM, the MSVC build tools and a Windows 10 or 11 SDK.

```powershell
blood build   # bloodypad.exe
blood run     # build and open
blood test
```

## Keys

| Keys | What they do |
|---|---|
| Ctrl+P, Ctrl+K | Open by name, or `:120` for a line |
| Ctrl+O, Ctrl+N, Ctrl+W | Open, new, close |
| Ctrl+S, Ctrl+Shift+S | Save, save as |
| Ctrl+F, Ctrl+H, F3 | Find, replace, next |
| Ctrl+G | Go to a line |
| Ctrl+E | Formatted or source |
| Ctrl+B, Ctrl+I | Bold, italic |
| Alt+Up, Alt+Down | Move the line |
| Alt+Z | Wrap lines |
| Ctrl+Shift+L | Light or dark |
| Ctrl+plus, minus, 0 | Size |
| Ctrl+Tab | Next tab |
| Ctrl+click | Follow a link |

## Where things are

| Files | What is in them |
|---|---|
| `text.blood`, `doc.blood`, `edit.blood` | The text, a document, and every change to it |
| `markdown.blood`, `layout.blood`, `page.blood` | From text to lines on screen; only what is visible is laid out |
| `app.blood`, `quick.blood` | What the window is doing, and what each input does to it |
| `theme.blood`, `draw.blood`, `overlays.blood` | Colors and drawing |
| `files.blood`, `main.blood` | Files, the window, and the loop between them |
| `window.c` | What Blood's `ui` has no call for: the frameless window, dropped files, one instance |
| `tools.blood` | `--capture OUT.png` draws a frame without a window |

Theme, size, wrapping and recent files are kept in `%LOCALAPPDATA%\Bloodypad\state.txt`.

## License

[MIT](LICENSE)
