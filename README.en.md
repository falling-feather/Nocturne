<p align="center"><img src="doc/readme/cover.png" width="100%" alt="Nocturne · A lightweight Windows notebook"></p>

<p align="center">
  <a href="https://github.com/falling-feather/Nocturne/releases/download/v0.4.0/Nocturne-0.4.0-windows-x64.zip"><strong>Download for Windows x64</strong></a> ·
  <a href="https://github.com/falling-feather/Nocturne/releases/tag/v0.4.0">Release notes &amp; checksums</a> ·
  <a href="https://github.com/falling-feather/Nocturne/issues">Feedback</a> ·
  <a href="README.md">简体中文</a>
</p>

# Nocturne

Nocturne is a local notebook for Windows. You can write, search, and collect sticky notes offline without an account. **The app interface is in Simplified Chinese.** This guide includes the labels you’ll see on screen.

![Writing a note with folders on the left and tasks on the right](doc/image/Nocturne-observatory-voyage.png)

## Start writing

1. [Download v0.4.0](https://github.com/falling-feather/Nocturne/releases/download/v0.4.0/Nocturne-0.4.0-windows-x64.zip) (40.8 MiB). Extract the **entire** ZIP to a folder and open `Nocturne.exe`. Keep its companion files together. Qt and Python installations aren’t required.
2. Choose an empty folder for your notes, separate from the app. If you already have a notebook, [read the upgrade instructions](#upgrading) first.
3. Press `Ctrl+N`, type a title, and press Enter to start writing. The status bar shows **已保存** once your note is saved.

While reading or working in another app, press `Ctrl+Alt+N` to jot an idea down in a sticky note. Later, press `Ctrl+Shift+B` in Nocturne to select several stickies, arrange them in order, and gather them into one note.

Closing the main window leaves Nocturne in the system tray so the global shortcut still works. Reopen it from the tray. Choose **文件 → 退出夜航** to quit.

## Pick up where you left off

![Tonight shows the local night sky alongside recent writing and unfinished tasks](doc/image/Nocturne-home.png)

| What you want to do | Shortcut |
| --- | --- |
| See recent notes and unfinished tasks on Tonight (今夜) | `Ctrl+Shift+H` |
| Find a note or menu command in the command palette (航令) | `Ctrl+P` |
| Search titles and note contents | `Ctrl+K` |
| Find or replace text in the current note | `Ctrl+F` / `Ctrl+H` |
| Turn selected text into a task | `Ctrl+Shift+T` |
| Enter or leave focus mode | `F11` / `Esc` |
| Change layout, colors, and text area width (外观) | `Ctrl+,` |
| Import documents or export the current note | `Ctrl+O` / `Ctrl+Shift+S` |

Import Markdown, text, HTML, or PDF files. Choose a **copy** to leave the original alone. If you **link** a file, edits can write back to it. PDFs are read-only. Web and PDF previews use the Microsoft Edge WebView2 Runtime. Offline Chinese transcription requires an optional download. AI integration via MCP is optional.

## Upgrading

Back up your data in the old app (**文件 → 立即备份本地资料**), exit via the tray, and extract the new ZIP into a fresh program folder. Open the new executable. If asked to locate your data, point to the original folder containing `notebook.sqlite3`.

The app takes a backup before upgrading an existing notebook to schema 11. If backup fails, the upgrade stops. To go back to an older app, use a pre-upgrade backup and keep your current data separate.

- **文件 → 资料目录与迁移** shows the current data folder and lets you move it.
- **文件 → 恢复中心** helps recover deleted notes, drafts, and individual notes from backups.
- **编辑 → 航迹** lets you compare saved versions.

Notes and backups stay on disk, without built-in encryption or cloud sync. Keep a separate backup of linked originals. Copy complete backups to another drive for protection against disk failure.

[Report an issue](https://github.com/falling-feather/Nocturne/issues/new) · [Third-party notices](THIRD_PARTY_NOTICES.md) · [Build guide in Chinese](doc/build.md)
