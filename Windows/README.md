# Tinycast for Windows

This Windows 11 x64 preview ports [Tinycast](https://github.com/abue-ammar/tinycast) at `6bcafac1` to C++17, Win32, Direct2D and DirectWrite. The Swift and Xcode projects remain in the same checkout. See [feature coverage](#feature-coverage) for the differences that remain.

## Run

Extract the portable ZIP and launch **Windows\Tinycast.exe**. Keep the adjacent **Dictionary** directory for offline definitions. The unsigned executable runs without installation, an administrator prompt or a separately installed runtime. Keep it at a stable local path if enabling launch at sign-in or URL handling.

The first launch walks through the shortcut and clipboard settings. Choose **Skip** to go straight to the launcher. Run **Welcome to Tinycast** to reopen the guide. To test a fresh session without recording clipboard history, start `Tinycast.exe --no-clipboard` when the app is closed. This leaves the saved setting unchanged. You can turn capture back on from Settings during the session.

Press **Alt+Space** to open or dismiss the palette. If Windows has already assigned that shortcut, Tinycast tries **Ctrl+Alt+Space**, **Ctrl+Shift+Space**, then **Alt+Shift+T**. The welcome guide, tray icon tooltip and Settings show the active shortcut. Click the tray icon if all shortcuts are busy. The bottom-left menu opens settings and includes Quit. Closing the palette leaves the launcher in the tray.

| Action | Shortcut |
|---|---|
| Navigate results, widgets or a grid | Arrows, Page Up, Page Down |
| Recall submitted searches and return to your draft | Alt+Up, Alt+Down |
| Delete the previous word or selected text | Ctrl+Backspace |
| Open or close Quick Look on a file | Space |
| Request a new window for a selected application | Ctrl+Shift+N |
| Run the highlighted result | Enter or double-click |
| Scroll the preview pane | Wheel over the preview, or Ctrl+Page Up or Down |
| Jump to the start or end of a preview or chat | Ctrl+Home or End |
| Clear search, go back, dismiss | Escape, one step at a time |
| Dismiss from any search | Ctrl+Escape |
| Search actions for the selected result | Ctrl+K or right-click |
| Open settings | Ctrl+, |
| Search files using the current launcher text | Ctrl+F |
| Copy the selected file path or expanded inline Quicklink | Ctrl+Enter |
| Show a file or a local application in File Explorer | Ctrl+Shift+Enter |
| Pin or unpin a result | Ctrl+P |
| Reorder a selected launcher favorite | Ctrl+Shift+Up or Down |
| Run a favorite or paste a pinned clip | Ctrl+1 through Ctrl+0 |
| Cycle launcher, Quick AI and clipboard | Tab or Shift+Tab |
| Cycle clipboard filters | Ctrl+Tab or Ctrl+Shift+Tab |
| Copy a history entry or emoji | Ctrl+Enter |
| Paste a history entry as plain text | Ctrl+Shift+Enter |
| Use a calculation as the next input | Ctrl+Enter |
| Create an item while browsing a library | Ctrl+N |
| Edit an eligible item | Ctrl+E |
| Confirm a dialog | Ctrl+Enter or click Confirm |
| Cancel a confirmation | Enter or Escape |

Text previews show up to 16,384 UTF-16 code units followed by an ellipsis for longer items. Copy and paste use the complete item.

**Tab from a launcher query sends the query to Quick AI** when configured. For an inline file search or drive path, Tab opens the file browser locally. Turn off Quick AI in Features to skip it. Clipboard searches carry over and chat drafts stay out of the next search.

Use **Actions** to assign a shortcut, set an alias, or hide an item. Backspace clears a recorded shortcut. Search Settings for **Assigned shortcuts** to inspect conflicts and **Hidden items** to restore an entry. A hidden command can still have a shortcut. Disabling its feature removes its command bindings while preserving the saved assignments.

## Faster searches

Type words in any order. For example, `half left` finds Left Half and `history clip` finds Clipboard History when capture is enabled. Exact titles and aliases come first. Tinycast also checks individual words in app, command and Quicklink titles for a single missing, extra, swapped or mistyped character. This works for searches of 4 to 48 characters, including `spoitfy`. System actions are excluded from this typo correction.

**Search history** stores up to 32 distinct submitted launcher queries of up to 256 characters each in memory. Alt+Up goes back, and Alt+Down moves forward to the unfinished draft. It clears when Tinycast quits. Select Clear Recent Searches in Actions or disable Remember recent searches under Privacy. Prompt answers, clipboard filters and chat messages are excluded.

**Web shortcuts** work immediately with Quicklinks enabled. Try `g C++ tutorials`, `gh tinycast` or `yt piano lessons`. Enter opens Google, GitHub or YouTube. Ctrl+Enter copies the URL. Your own aliases take priority. These shortcuts send no traffic while you type.

**Applications** support Ctrl+Shift+N for a new launch and Ctrl+K for more actions. Tinycast can switch to a matching running app. Quit and Restart request a normal close of the matching windows after confirmation. Restart waits up to 30 seconds for the windows to close. Save your work before confirming. Run as Administrator uses Windows’ elevation prompt on supported desktop applications. Some applications only allow one instance, keep a background process after their windows close, or do not provide a matching executable path or app identity. Shared system hosts are excluded from window control.

**File Search** opens with Ctrl+F and carries your current text into the file browser. Type `file: budget report` to stay in the launcher, or paste a drive path such as `"C:\Work\Project Brief.md"` or a home-relative path like `~\Downloads`. Enter opens a result, Ctrl+Enter copies its path, and Ctrl+Shift+Enter selects it in Explorer. Ctrl+F or Tab on inline results opens the preview with the same file selected. A direct path is checked on a worker without crawling folders. Ordinary launcher queries never start the file index.

**Quick Look** opens with Space on a file result in either search view. Space or Escape closes it, the arrows move through results, and Page Up, Page Down or the wheel scroll text. Keep typing a filename after Space and the space is preserved. The preview reads up to 16,384 text characters, the body text of a DOCX, an image, or the first page of a PDF. It skips offline placeholders and limits images and PDFs to 32 MiB, DOCX files to 16 MiB and the decoded preview to 1,100 pixels on its longest edge. It does not run document macros. PDF previews use an on-demand Windows software rendering device with a bounded output surface.

**Quicklinks** can take one argument directly in the launcher. Create a Quicklink named `Web Search` with the link `https://www.google.com/search?q={query}`. Find it, press Ctrl+K, choose **Set Alias** and enter `g`. Type `g Windows & C++` or `Web Search Windows & C++` and press Enter to open the search. Ctrl+Enter copies the resulting URL. The first `{query}` or `{argument}` field receives the text after the name or alias. Additional required fields still prompt. With no inline text, Enter keeps the normal prompt and Ctrl+Enter copies the saved template.

## Using the Windows features

- **Timers** accept `timer 15m`, `timer 1h30m Focus`, `remind me in 30m to stretch` and `remind me to call Sam in 10 minutes`. Press Enter to start. Open Timers to see the countdowns. Select one and press Enter, then Ctrl+Enter to cancel. Tinycast stores up to 64 timers locally for up to 30 days each. Leave it in the tray for alerts. Missed alerts appear when the app restarts or Windows resumes. The time syntax uses English units.
- **Clipboard History** offers Ctrl+K actions on text for uppercase, lowercase, title case, whitespace cleanup, extracting HTTP and HTTPS links, and saving a snippet. Saving a snippet opens the editor for review. Paste actions replace the current clipboard, leaving the original history item available.
- **Appearance** in Settings includes five accent colors, four transparency levels, an optional 90 ms opening fade and compact or expanded window modes. The fade respects Windows animation settings and stops on input. The animation is disabled by default.

- **Power controls** include Sleep, Hibernate, Sleep Displays, Lock Screen, Show Screen Saver, Sign Out, Restart and Shut Down. Press Enter on Sleep or Hibernate to request that state immediately. Sleep Displays turns off the monitors. Sign Out, Restart and Shut Down require Ctrl+Enter or a click on Confirm. The app respects Windows power policy. Run `powercfg /a` in a terminal to see which states your PC supports.
- **Audio** uses the Windows default device for volume steps, presets and microphone or speaker mute. Choose Set Volume to enter a number from 0 to 100. Play or Pause, Previous Track and Next Track use media keys.
- **Calculator** understands inputs such as `1 kg + 500 g to g`, `1 hr 30 min`, `25% of 80`, `median 3, 1, 2, 7`, `today + 5 days`, `3 pm india in utc`, `time in london` and `#6A89CC`. Use Actions to clear history.
- **Define Word** looks up English headwords offline using [WordNet 3.0](https://wordnet.princeton.edu/). Pick a sense and press Enter to copy its definition.
- **Manage Widgets** adds or removes up to four cards. Remove a card to free a slot. Right-click a card or use Ctrl+K to move it left or right. Up from the first result selects a card. Left and Right move between cards, Enter opens one, and Down returns to results.
- **File Search** accepts up to eight absolute folder paths in Settings separated by `|`. The transient SQLite index runs on a worker. Directory notifications refresh matches in both the launcher and the file browser. The crawler skips hidden, system and reparse-point entries, common build folders and depths beyond 32.
- **Notes** are plain Markdown. Use Ctrl+F to find text, Enter and Shift+Enter to move between matches, Ctrl+H to navigate headings, Ctrl+B, Ctrl+I and Ctrl+K to toggle inline formatting, and Ctrl+O to find another note. In Search Notes, Ctrl+Delete moves a closed note to Recently Deleted. Open Recently Deleted from Actions and press Enter to restore it.
- **Quicklinks and snippets** share named prompts, selection, clipboard, UUID, locale and date placeholders. Try `https://www.google.com/search?q={query}`, `Hello {argument name="Recipient"}`, `{argument options="Yes, No"}`, `{clipboard offset=1 | uppercase}`, or `{time offset="+3h +30m"}`. Snippets also support `{snippet:Signoff}` and `{cursor}`. Quicklinks percent-encode argument values in URLs.
- **Snippet keywords** are optional. Use Set Expansion Keyword in a snippet’s Actions, then enable expansion in Privacy. A plain snippet such as a signature can expand from `!sig`. The listener responds to value changes in standard Win32 Edit controls. It skips password and read-only controls and checks only the end of a line up to 96 UTF-16 units long. The text is never stored as a typing history. Other editors and dynamic templates use the launcher or a shortcut.
- **Custom commands** require enabling Custom shell commands and confirming each execution. Command Prompt reads argument values from child environment variables. Use `echo !TC_ARG1!` to ask for an argument. Up to nine numbered values are supported. Only run commands you understand.
- **Quick AI** uses a configured OpenAI-compatible chat completions endpoint. Configure the URL and model before entering a key. Use Actions to stop a response or reopen chat history. Scrolling up pauses automatic scrolling during a reply. Use Ctrl+End to follow the latest text again. Disable Stream responses for a provider that only supports ordinary JSON. Stop discards further output. A pending HTTP read can take until its timeout to return. Quick Actions on selected text requires separate consent. Create Quick Action saves an instruction and opens it with the selection for review before sending.
- **Calendar** combines manual entries, a watched local `.ics` file, a private HTTPS subscription and the default calendar in running classic Outlook. Each source is optional. My Schedule, launcher search, the Agenda widget, the tray tooltip and Join Next Meeting share the event list. Choose Meeting Details from the Ctrl+K menu. Use Settings to opt in to auto-join and choose a lead of 0, 1, 2, 5 or 10 minutes. Automatic opening is limited to recognized HTTPS Google Meet, Teams, Zoom and Webex hosts. Review your calendar sources before enabling it.
- **Language** in Settings switches the launcher immediately. English command names still match. The embedded packs cover German, Spanish, French, Japanese, Korean, Portuguese, Russian and Simplified Chinese. The default follows Windows. Untranslated text falls back to English.
- **Window management** supports snapping, size changes, multi-display movement, layout capture and rooms. Capture a layout with the desired windows visible, then run its name from the launcher. Missing programs require confirmation before relaunching.
- **Links** can be registered under Privacy. Examples include `tinycast://search?fallbackText=2%2B2`, `tinycast://command/search-emoji` and `tinycast://settings/clipboard`. Confirm once with Ctrl+Enter. For eligible searches and browsers, Ctrl+Shift+Enter remembers that exact URL on this PC. Use Forget allowed links to clear those approvals.

## Windows integrations

### Currency and everyday calculations

Type a conversion in the launcher or run **Currency Converter** to start with the amount selected. On first use, press Enter on **Enable Currency Conversion** and Ctrl+Enter to approve a download. Choose **Download exchange rates** in Privacy to turn it off and remove the cached table.

| Type | Result |
|---|---|
| `$25 to INR`, `₹1,200 in euros`, `USD 25 GBP` | Convert between two currencies |
| `USD to INR` | Convert one dollar |
| `€25` | Convert to the Windows region currency if it differs |
| `₹1,00,000 split 4` | Share a bill between four people |
| `15% tip on $80` | Show the tip and the total |
| `15% tip on $80 split 2` | Show each person's share including the tip |
| `days until 2027-01-01`, `days since 2025-03-01`, `in 10 days` | Count calendar days or find a date |

The currency card shows both amounts with symbols and currency names. It groups rupees as `₹ 1,23,456.78` and US dollars as `$ 123,456.78`. Under the arrow, **Updated 5 minutes ago** tells you when Tinycast last downloaded the rates successfully. The provider may have published those rates earlier. The label changes while the card is open without making network requests.

Enter copies the plain number without commas or symbols. Ctrl+Enter puts it back into the search field. Ctrl+K offers **Copy with Currency**, **Reverse Conversion** and **Refresh Exchange Rates**. Reverse starts from the displayed value, which may be rounded. Use three-letter codes for clarity. The input symbols `$`, `₹`, `€`, `£` and `¥` mean USD, INR, EUR, GBP and JPY respectively. Use a period for decimals.

When enabled, Tinycast downloads the full table from [tinycast.dev](https://tinycast.dev/api/v1/currencies) over HTTPS on demand. The request contains no amount or query. Quotes are indicative and can differ from a bank's exchange rate. Conversions reuse local quotes for 24 hours. If the next refresh fails, **Cached** shows the age of the last successful download. Automatic retries wait five minutes and require another conversion. **Refresh Exchange Rates** also works from the launcher. Bill splitting, tips and date math work offline without enabling rates.

### Extensions

Run **Manage Extensions** to toggle individual packs. Text Tools, Developer Tools, Web Searches and Force Quit Applications start enabled. They run on demand without a background process. Typing a search shortcut sends no request. Enter opens the browser for web searches or copies a local result. Ctrl+Enter copies a web link. With Quicklinks disabled, web search extensions are unavailable.

| Pack | Examples |
|---|---|
| Text Tools | `words Hello world`, `upper hello`, `lower HELLO`, `title my notes`, `slug New Project` |
| Text Tools | `cleanurl https://example.org/?utm_source=mail&id=7` removes common tracking parameters and keeps the rest of the URL |
| Developer Tools | `uuid` copies a new ID, `epoch` copies the current Unix time, `epoch 1700000000` shows a local date and time. Thirteen-digit timestamps use milliseconds. |
| Developer Tools | `urlencode a & b`, `urldecode a%20%26%20b` |
| Web Searches | `maps Central Park`, `wiki Apollo 11`, `reddit mechanical keyboards`, `so C++ vectors` |
| Force Quit Applications | `kill chrome` shows one-click results. Use `kill` or `force quit chrome` for the list with confirmation. |
| Palette Colors | Enable this optional pack and run **Browse Palette Colors** to filter colors and copy hex codes. Keep the packaged `Examples` folder beside Tinycast.exe. |

Local text tools take up to 2,048 characters of inline input. Word count uses whitespace boundaries. Character count uses Unicode code points. Submitted text tool inputs stay out of recent searches and calculator history. Clipboard results follow normal clipboard behavior.

#### Force quit a frozen app

**One click or one Enter press** — Type `kill chrome` in the launcher and click the matching row, or press **Enter** for a single match. This immediately ends the process without a confirmation dialog. The red **Force Quit** button and process ID identify each target.

Use an app name, executable name such as `chrome.exe`, or exact process ID. Exact matches take priority over partial names. If multiple processes match, click the one you want or use the arrow keys and **Enter**. Window titles are excluded from this shortcut. **F5** refreshes the results.

Tray apps and apps without a normal window appear under **Background Processes**. For example, type `kill raycast` even when the Raycast launcher is hidden. The list is captured when you start a search and refreshed on demand. Same-executable background children, such as browser renderers, are omitted.

For a confirmation step or to search window titles, use the full list.

1. Type **Force Quit Applications** or `kill` and press **Enter**. You can also select a running app in the launcher and choose **Ctrl+K → Force Quit**.
2. Filter by app name, window title, executable or process ID. Unresponsive apps appear first. **F5** refreshes the list.
3. Select a row and press **Enter** to review the executable and process ID. **Esc** or plain **Enter** cancels. **Ctrl+Enter** confirms.

**Force quitting closes every window owned by the selected process and loses unsaved changes.** Try **Quit Application** first if the app can still respond. Force Quit targets one process. Other processes, including helpers, can keep running.

The list groups visible windows by process and includes only apps owned by the current user in the current Windows session. It excludes the launcher itself, Explorer, critical processes, common shared hosts and background processes in the Windows system folder. Tinycast rechecks the process ID, executable, owner, session, creation time and any original window before acting. It never requests elevation. Windows may deny access to a protected or elevated app.

#### Add a local extension

In **Manage Extensions**, choose **Open Extensions Folder** and add a complete `.tcext` folder. Turn on **Enable external extensions** to discover bundles and watch for folder changes. Each installed bundle has a switch. Remove its folder to uninstall it. Tinycast uses its own Windows format. Raycast Store packages cannot run directly.

For a search extension, create `docs.tcext\Contents\Resources\extension.json` with the following contents. No executable is needed. Run **Search MDN**, enter a search and review the destination before confirming. Tinycast requires an HTTPS URL with one `{query}` placeholder after the hostname and encodes the input as a URL component.

```json
{
    "api": "1.0",
    "id": "docs",
    "name": "Web Docs",
    "type": "search",
    "commands": [
        {"name": "mdn", "title": "Search MDN", "url": "https://developer.mozilla.org/en-US/search?q={query}"}
    ]
}
```

#### Native extensions

Only install code you trust. The launcher asks before each launch. Native extensions run with your Windows user permissions and can access the system directly. The app’s prompts govern requests through the host protocol. The Windows job object closes child processes when their session ends.

Native bundles use the Tinycast 1.0 manifest under `<id>.tcext\Contents\Resources\extension.json` and require a Windows executable under `Contents\Windows\<id>.exe`. The bundled [example source](examples/colors/colors.cpp) shows how to exchange length-prefixed UTF-8 JSON using stdin and stdout. Windows supports arguments, masked input, preferences at launch, list and grid results, plain-text detail, basic forms, local and remote search, actions and selected host requests. The host limits frames to 2 MiB inbound, 1 MiB outbound and views to 1,024 rows. It rejects unsupported host requests. A macOS executable must be ported and rebuilt.

### Quick AI and MCP

Set a chat completions URL and model, then open **MCP Servers**. Add a trusted local executable and optional arguments, or an HTTPS endpoint. HTTP is accepted only for loopback. Select a server for Test connection, Pause, Remove and trust settings. HTTP servers can store a bearer token in Windows Credential Manager. Keep secrets out of arguments and URLs. Turn on **Use MCP tools in Quick AI** to activate configured servers. The first eight enabled servers in name order participate in each turn.

The provider receives tool schemas and results. **Ctrl+Enter** allows one proposed call. **Ctrl+Shift+Enter** allows that server for this chat in memory. Enter or Escape declines. **Always allow** in the server settings grants ongoing access on this PC, including new tools the server adds. Choose **Ask before calls** to revoke it. Disabling MCP clears temporary chat grants. Raw calls and results stay out of saved history, but the model can include the information in its answer.

This client uses the 2025-06-18 protocol, stdio or HTTP POST, and OpenAI-compatible function calls. Turns with servers use ordinary JSON completions. Up to 64 tools are advertised. The default limit is 25 rounds and can be changed in Settings. The host caps the cumulative request size at 1 MiB and the total call count at 100. Local server processes exit after the turn.

### Cloud sync

Choose **OneDrive or synced folder** in Settings and enter the path of an existing local folder managed by your sync provider. Choose the corresponding folder on the second PC. Tinycast creates a `Tinycast Sync` subfolder. Files contain readable JSON. Anyone with access can read and change synced content. The sync provider handles account authentication and transport.

The Windows format includes Markdown notes, snippets, supported HTTP(S) quicklinks and display preferences. Links using clipboard or selection placeholders are excluded. Permissions, executable commands, credentials, keyboard bindings, keyword triggers, AI conversations, calendar URLs and clipboard history stay local. Sync waits for editors to close. Changes trigger a background merge and **Sync Now** triggers it manually. Disabling sync leaves existing copies in place.

Each record has its own file. Deletions use explicit markers. If both devices edit an item, the incoming copy wins and a local copy is retained in `%LOCALAPPDATA%\Tinycast\Sync Recovery`. Remote note deletions also move the note to Trash. Review any skipped items before relying on sync as a backup. The feature does not connect to Apple CloudKit.

### Windows release updates

Automatic updates start off. This preview ships without a configured publisher, public key or hosted Windows feed. If a trusted publisher supplies both, set **Windows update feed** to the HTTPS address of its signed JSON feed, then enter the path to the independently obtained `.pub` file. Confirm only if you intend to trust that publisher to install code. **Check for Updates** runs a manual check. Automatic checks run at startup and every 12 hours.

Tinycast verifies the publisher signature, product, increasing build number, executable digest and Windows x64 image format. It stages an update locally and checks it again on Quit. The previous executable is retained as `Tinycast.exe.previous`. Installation requires a writable app folder. Reopen Tinycast to use the new build. This updates the executable only. Replace the full ZIP when dictionary or other auxiliary files change.

For maintainers, increase `buildNumber` in `src/updates.cpp` before building a new release. After testing, run the following from Windows PowerShell with a publisher-controlled RSA signing certificate in the current user's personal store. The command produces `release.json`, `publisher.pub` and `Tinycast.exe` under `dist`. It does not publish them. Use the `-SelfTest` switch alone to verify signing with an ephemeral key and no output files.

```powershell
.\Windows\release.ps1 -Thumbprint <certificate-thumbprint> -BinaryUrl https://your-host.example/Tinycast.exe
```

## Local data and network access

The application stores data under `%LOCALAPPDATA%\Tinycast`. Notes are UTF-8 files in `Notes`, with deleted notes in `Trash`. SQLite stores settings, ranking, reusable items, layouts and conversations. Clipboard history has a separate database.

Clipboard history starts enabled. Copied data can include sensitive content and has no application-level encryption. Turn off Clipboard history in Settings to stop capture. Clear unpinned clipboard history preserves pins. Tinycast honors supported exclusion formats, ignores its own writes and references files by path. Unpinned entries expire after 30 days or 500 entries. Unpinned bitmap and RTF data share a 256 MiB budget. Individual text and RTF captures are limited to 2 MiB each and bitmaps to 32 MiB.

Choose **Copy Text from Image** to run local Windows OCR. A short-lived worker receives a downscaled image through a private memory mapping. Automatic indexing of newly copied images is optional and off by default. Recognized text is searchable and is deleted with the clip. Windows must have an appropriate OCR language installed.

Online exchange rates, sign-in startup, shell commands, keyword expansion, selection actions and URL registration require explicit setup. Quick AI sends a prompt and recent conversation history to the chosen provider. Windows Credential Manager stores the API key. Changing the endpoint removes that key. The web fallback opens a search in the default browser.

**Mirror preferences to settings.json** in Settings is optional. It watches `%LOCALAPPDATA%\Tinycast\Preferences\settings.json` for edits. Values in this Windows schema are strings. The file accepts `theme`, `compact`, `size`, `widgets`, `cards`, `columns`, `tone`, `gap`, `language` and `joinLead`. Editing the file applies recognized preferences without rewriting the file. Changing those preferences in Tinycast writes a new snapshot. Turning off the mirror leaves both your settings and the file in place.

Windows JSON exports include appearance, widgets, aliases, favorites, hidden items, snippets and quicklinks. They omit credentials, permissions, keyboard bindings, keyword triggers, clipboard data, notes, conversations, saved link approvals and custom commands. Review destinations before importing links.

## Feature coverage

| Area | Remaining differences from upstream |
|---|---|
| Launcher | Some prompts, editor controls and Windows-only labels remain in English. Settings use a palette. Modifier-only gestures, a hyper key, remapping and separate inline fields for multiple arguments are absent. |
| Clipboard | No PDF extraction, HTML-specific storage or media playback. File clips require the original path. |
| Calculator and dictionary | Partial unit grammar, time-zone aliases and date arithmetic. No full holiday, ingredient or cryptocurrency engine. English WordNet headwords replace macOS dictionaries. |
| Files and window management | The Windows Shell supplies apps, and menu search reads traditional Win32 menus. No custom-UI menu bridge or visual layout designer. Elevated, slow-starting and packaged apps may behave differently. Layouts match executable paths. |
| Notes, snippets and scripts | Partial Markdown editing. Snippets are stored in SQLite. Keyword support is limited to the Windows controls described above. Custom commands use Command Prompt and display output in its console. |
| Emoji | Uses the original catalog. Glyph coverage varies by Windows font and some flag sequences render as separate symbols. |
| AI and extensions | Quick AI runs in the palette. No detached chat, plan usage gauge, vendor CLI back ends or MCP OAuth browser flow. Extensions lack store installation, background and menu-bar modes, advanced previews, pagination and the full macOS host API. |
| Calendar and widgets | ICS supports local, UTC and recognized named zones, daily and weekly rules, intervals, counts, end dates, weekday filters and exclusions. Complex recurrence overrides, new Outlook account integration and full attendee detail remain unavailable. Eleven local cards include agenda, notes, clocks, battery, memory and storage. No weather, flight tracking or third-party widgets. |
| Windows integration | Windows Camera, voice typing, Settings and media controls supply native equivalents. No in-palette camera preview, offline dictation model manager, uninstall cleanup or Apple Shortcuts bridge. |
| Data and distribution | No complete macOS backup, Raycast migration, full settings-file schema or Authenticode signature. Cloud sync uses a Windows-specific subset. Windows releases require their own trusted publisher. |

## Build and verify

Use Windows 11 x64, Visual Studio 2019 Build Tools 16.11 or newer, Desktop development with C++, and the Windows 11 SDK with C++/WinRT. From the repository root in Command Prompt run

```bat
Windows\build.cmd test
```

The build uses MSVC with warnings as errors and the static C++ runtime. It packages the original icon and emoji catalog and extracts the bundled WordNet data. It needs no package manager or network connection. The output is `Windows\build\Tinycast.exe` with adjacent `Dictionary` and `Examples` directories. To refresh the checked-in translations in the original repository, run `python Windows/localize.py`. Building from a release ZIP uses the embedded tables.

- **`--test`** runs model, SQLite, rendering, integration and memory checks. It renders PNGs, exercises Windows OCR where installed, enumerates Shell applications and writes working-set and handle counts to `test.txt`. Benchmarks at 150% scale time drawing, typing, moving between results, scrolling and reopening. The cached currency and text tool benchmarks measure filtering without rendering. They include foreground input handling and drawing to the window surface. Background icon completion, screen presentation and compositor latency are outside the input timing. CPU milliseconds are summed across process threads and can exceed elapsed time.
- **`--e2e`** drives the Win32 message loop on a separate, non-interactive desktop. It uses a disposable profile, native edit controls, layered windows, on-disk SQLite, a directory watcher, shortcut registration and an HTTP server bound to loopback. It tests a packaged extension, stdio and HTTP MCP, a local subscription, two sync profiles, language switching and a signed loopback download with an ephemeral publisher key. It writes `e2e.txt` and screenshots alongside the executable. Extension checks cover the built-in packs, local JSON searches, approval prompts, individual bundle switches and native commands. The currency checks use a loopback feed with fixed quotes for consent, caching, offline conversion, retry limits and reversing a result. A six-second visible idle sample records process CPU time as a percentage of one logical processor, working set, private commit and caret transitions. It creates disposable windows for switch, quit and restart checks. Force Quit checks use disposable processes on the private desktop. They cover tray apps, windowless processes, one-click selection between same-name processes, Enter on a single match, cancellation, stale identities and confirmed termination. New application launches and elevation requests stop at a test receiver. Quick Look reads local PNG, DOCX, PDF and text fixtures. The suite also tests timer delivery, cancellation, saved alarms, history recall, clipboard transformations, keyboard word deletion, undo and appearance changes. It routes power, session, media and audio requests to a test receiver before any device changes. It simulates hotkey delivery, clipboard content and paste, checks URLs and file paths at their launch boundaries and cancels shell commands. It does not operate on the interactive clipboard or send physical keyboard input to other apps.
- Hardware actions, the normal tray experience, startup and URL registration, live Outlook, OneDrive replication, production release infrastructure, external AI providers, third-party UI Automation and physical multi-display behavior still need interactive verification. The macOS suites require the Apple toolchain.

To package the build, run

```bat
powershell.exe -NoProfile -ExecutionPolicy Bypass -File Windows\package.ps1
```

The ZIP under `Windows\dist` includes the executable, dictionary, source, build resources and license notices. Rebuilding an extracted release reuses the extracted dictionary files.

## Memory and licensing

The message loop sleeps between events. A blinking caret updates a small strip of pixels. While the palette is visible, the renderer reuses up to 64 short text layouts. Dismissing the palette releases its surface, Direct2D bitmaps, file watches, transient index, search rows and text layouts. For quick reopens, it keeps the graphics factories and a strip of the rounded background (up to 1 MiB) for two seconds in the tray.

Windows Shell icon lookups run off the input thread. Only the latest visible results wait behind the current batch. The cache retains up to 48 icons of at most 48 × 48 pixels each, or 432 KiB of pixel data. SQLite uses a 1 MiB page-cache budget per connection. The emoji raster cache holds at most 160 cells while open and 64 when hidden. Dictionary lookups map one part of speech at a time and read only matching definitions. Full-size clipboard bitmaps stay out of the result rows.

Tinycast is distributed under the [AGPL-3.0 license](../LICENSE) with [third-party notices](../NOTICE.md). WordNet 3.0 data comes from the [NLTK data distribution](https://github.com/nltk/nltk_data/blob/gh-pages/packages/corpora/wordnet.zip) under its [own license](https://wordnet.princeton.edu/license-and-commercial-use). The original notice accompanies the database in `resources/WordNet-LICENSE` in this checkout and `Dictionary/LICENSE` in the portable ZIP.
