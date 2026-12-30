<img src="booknotes_desktop.svg" alt="Booknotes" width="120">

# Booknotes for the desktop

Read books, mark passages, write notes and share them. No account, no AI, no ads. Written in C with NAppGUI.

## Features

- Opens epub, mobi, azw3, fb2 and cbz files without copy protection
- Finds and downloads free books from Project Gutenberg
- Select text with the mouse, then **Note** or **Share quote**
- **My notes**: all notes of all books in one place, with search, edit and delete; share one, some or all
- Notes are saved in a SQLite database and stay there when the book is deleted
- Share chosen books directly with friends on iPhone, Android and desktop with [iroh](https://www.iroh.computer)
- **Menu** at the top left for books, notes and chapters; **Settings** at the top right for text size, colors, help and contact

Turn pages with the arrow keys, the mouse wheel, or a click on the left or right side of the page.

## Sharing with friends

1. **Menu** → **Share my library**: enter your name, switch sharing on and choose the books
2. Your friend scans your QR code with a phone, or adds your invite under **Friends**
3. Your friend types your name in the library search, opens your library and chooses **Get**

Both devices need an internet connection and Booknotes open. The connection is encrypted; when the devices cannot reach each other directly, it goes through the public iroh relays. Everyone with your invite can get the books you chose. Notes are not shared this way.

## Build

Needs CMake, a C compiler, Rust, SQLite 3.38 or newer, libcurl, NAppGUI 1.5.1 and, on Linux, WebKitGTK.

```sh
./ask.sh
```

- Task 11 installs the tools and NAppGUI
- Task 12 builds the iroh library (once, takes several minutes)
- Task 1 builds Booknotes, task 2 starts it

The code has Windows parts, but there is no Windows build script yet.

Books, notes and settings are in `~/.config/booknotes` on Linux.

## License

GPL 3, see `LICENSE`. The page engine is [foliate-js](https://github.com/johnfactotum/foliate-js) (MIT), with zip.js (BSD 3-Clause) and fflate (MIT); their licenses are in `reader/foliate-js`. Sharing uses iroh and iroh-c-ffi (MIT or Apache 2.0), the window NAppGUI (MIT), the QR code the QR Code generator library by Project Nayuki (MIT).
