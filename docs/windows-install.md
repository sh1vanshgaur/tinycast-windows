# Set up Tinycast on Windows 11

[Download Tinycast for Windows x64](https://github.com/sh1vanshgaur/tinycast-windows/releases/download/v10011/Tinycast-Windows-x64.zip) · [Build 10011 release notes](https://github.com/sh1vanshgaur/tinycast-windows/releases/tag/v10011)

Tinycast runs from a folder on your PC. You don’t need an installer, administrator access or a separate runtime. This build is **unsigned**, so Windows may show a warning. Only open the app if you trust its source.

## 1. Unpack the app

1. Download **Tinycast-Windows-x64.zip** from the link above. The files labeled **Source code** on GitHub are for developers.
2. Open **Downloads** in File Explorer. Right-click the ZIP and choose **Extract All…**.
3. Choose a folder you’ll keep, such as **Documents → Tinycast**, and click **Extract**.
4. In the extracted folder, open **Windows** and double-click **Tinycast.exe**. If Windows hides file extensions, look for **Tinycast** with the type **Application**.

Keep **Dictionary** and **Examples** beside the app. To put Tinycast on your desktop, right-click the app and choose **Show more options → Send to → Desktop (create shortcut)**.

## 2. Choose your shortcut and privacy settings

The welcome guide shows which shortcut opens Tinycast. The default is <kbd>Alt</kbd> + <kbd>Space</kbd>. If it’s taken, Tinycast tries **Ctrl+Alt+Space**, **Ctrl+Shift+Space**, then **Alt+Shift+T**.

**Clipboard history is on by default.** Copied items can include sensitive information. Tinycast saves them locally without app-level encryption. Turn capture off in the welcome guide or later in **Settings → Privacy**. [Read about local storage](../Windows/README.md#local-data-and-network-access)

To change the shortcut at any time, open Tinycast and press <kbd>Ctrl</kbd> + <kbd>,</kbd>. Under **General**, select **Open Tinycast**, press <kbd>Enter</kbd> and press the new combination, such as <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>Space</kbd>.

<img src="images/windows/settings.png" width="710" alt="General settings with Open Tinycast selected and Launch at sign-in directly below it">

Turn on **Launch at sign-in** here if you want Tinycast to start with Windows. Keep the app in the same folder afterward.

## 3. Try a search

Press your shortcut, type `12 km to mi` and press <kbd>Enter</kbd> to copy the result. Try an app name next. Press <kbd>Ctrl</kbd> + <kbd>K</kbd> to see actions for the selected result.

- **Forgot the shortcut?** Hover over the purple lightning bolt near the clock to see it, or click the icon to open Tinycast. If the icon is hidden, click the up arrow in the taskbar.
- **Skipped setup?** Search for **Welcome to Tinycast** to reopen the guide.
- **Want to exit?** <kbd>Ctrl</kbd> + <kbd>Esc</kbd> hides the launcher. To stop the app completely, right-click the tray icon and choose **Quit Tinycast**.

## Update an existing copy

Your settings, notes and clipboard history live in `%LOCALAPPDATA%\Tinycast`, separate from the app folder.

1. Choose **Quit Tinycast** from the tray menu. To make a backup, paste `%LOCALAPPDATA%\Tinycast` into the File Explorer address bar and copy that folder to a private location while the app is closed.
2. Extract the new ZIP and copy the contents of its **Windows** folder into the previous **Windows** folder. Replace matching files when prompted.
3. Start **Tinycast.exe** from its usual location. Hover over the tray icon to check your shortcut.

<details>
<summary>Optional · Check the downloaded ZIP</summary>

Open the folder containing the ZIP, right-click an empty area and choose **Open in Terminal**. In PowerShell, run this command.

```powershell
Get-FileHash -Algorithm SHA256 -LiteralPath '.\Tinycast-Windows-x64.zip' | Select-Object -ExpandProperty Hash
```

Compare the result with the [SHA-256 checksum for build 10011](https://github.com/sh1vanshgaur/tinycast-windows/releases/download/v10011/Tinycast-Windows-x64.zip.sha256). Uppercase and lowercase letters are equivalent. If the values differ, discard the ZIP and download it again.

</details>

[More searches to try](../README.md#try-these-searches) · [All keyboard shortcuts](../Windows/README.md#run) · [Set up extensions](../Windows/README.md#extensions)
