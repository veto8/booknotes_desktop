# Agents7.md — booknotes_desktop

Desktop version of `gitlab/booknotes` (Android, the original) in C with NAppGUI. Same features, same documents, same sharing protocol. iPhone version: `github/booknotes`. Scope: read, make notes, select text and share it, share books with friends. No AI, accounts, translation, statistics or read-aloud.

## Stack
- C11, NAppGUI 1.5.1 in `/usr/local/nappgui`. Newer versions renamed functions (`tableview_new_column_text`, `label_min_width`, `comwin_open_file`), so use the names of 1.5.1.
- SQLite 3.38 or newer; its JSON functions read and write all JSON, there is no other JSON code
- libcurl for Gutendex and Gutenberg
- iroh through `n0-computer/iroh-c-ffi`, built by `ask.d/build_iroh.sh` into `iroh/`; keep its iroh version equal to the phones

## Structure (`src`)
- `main.c` — window, drawers, screens, answers to messages
- `dialogs.c` — questions, note editor, share dialog
- `library.c` — books, notes, friends, catalog; all SQL
- `store.c` — SQLite connection, rows, settings
- `server.c` — local web server for the book page
- `peer.c` — iroh; `web.c` — downloads; `messages.c` — messages from threads to the window
- `platform.c` — threads, files, text, SHA-256 for Linux, macOS and Windows
- `third_party/` — QR code generator, iroh header
- `../reader/` — copy of `app/src/main/assets/reader` from Android plus `desktop.html` and `desktop.js`. Change `reader.js` in the Android project first, then copy it here.

## Rules
- Documents, invite link and protocol are described in `gitlab/booknotes/Agents7.md`. Change them in all three apps together.
- Only the main thread may call NAppGUI. Threads send a message with `message_send`; `i_update` handles it.
- NAppGUI's WebView can only open addresses. The page therefore talks to `server.c`: events with `POST event/<name>`, commands with a waiting `POST commands`.
- `server.c` listens on 127.0.0.1 only, and every address needs the random key of the open book. Do not use `bsocket_server`; it listens on all networks.
- Books can contain scripts. The Content-Security-Policy in `server.c` blocks them; keep it.
- Data is in `~/.config/booknotes`: `booknotes.sqlite`, `peer.key`, `books/`.
