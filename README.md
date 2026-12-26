<p align="center">
  <img src="docs/images/icon.png" width="88" alt="">
</p>
<h1 align="center">Tinycast for Windows</h1>
<p align="center">
  A native Windows 11 launcher for opening apps, finding files and getting quick answers.<br>
  Press <kbd>Alt</kbd> + <kbd>Space</kbd> and start typing.
</p>
<p align="center">
  <a href="https://github.com/sh1vanshgaur/tinycast-windows/releases/download/v10011/Tinycast-Windows-x64.zip"><img src="docs/images/windows/download.svg" width="294" alt="Download Tinycast for Windows x64"></a>
</p>
<p align="center">
  <a href="https://github.com/sh1vanshgaur/tinycast-windows/releases/tag/v10011">Build 10011</a> &nbsp;·&nbsp; 9.8 MiB ZIP &nbsp;·&nbsp;
  <a href="docs/windows-install.md">Installation guide</a> &nbsp;·&nbsp;
  <a href="Windows/README.md">All commands</a>
</p>
<p align="center">
  <img src="docs/images/windows/palette.png" width="710" alt="Tinycast showing pinned Windows apps, numbered shortcuts and suggested commands">
</p>

## Get started

1. [Download Tinycast-Windows-x64.zip](https://github.com/sh1vanshgaur/tinycast-windows/releases/download/v10011/Tinycast-Windows-x64.zip) for **Windows 11 x64**. The app is portable and unsigned.
2. Right-click the ZIP, choose **Extract All…** and pick a folder you want to keep.
3. Open the extracted **Windows** folder and double-click **Tinycast.exe**. Leave the **Dictionary** and **Examples** folders beside it.
4. Choose your shortcut in the welcome guide. Try `12 km to mi` and press <kbd>Enter</kbd> to copy the answer.

**Shortcut already taken?** Click the purple lightning bolt near the clock. Open Settings with <kbd>Ctrl</kbd> + <kbd>,</kbd> and select **Open Tinycast** to record another shortcut, such as <kbd>Ctrl</kbd> + <kbd>Shift</kbd> + <kbd>Space</kbd>.

**Clipboard history is on by default.** Tinycast stores copied items locally without app-level encryption. You can turn capture off during setup or in **Settings → Privacy**. [How Tinycast handles your data](Windows/README.md#local-data-and-network-access)

## Inside the launcher

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/images/windows/currency.png" alt="A sample conversion from US dollars to Indian rupees with the age of the last rate download">
      <h3>Convert as you type</h3>
      Type <code>25 USD to INR</code> to see both amounts. Approve the first rate download, then use cached rates offline. The screenshot uses sample rates.
    </td>
    <td width="50%" valign="top">
      <img src="docs/images/windows/emoji.png" alt="A searchable grid of emoji in Tinycast">
      <h3>Paste without switching apps</h3>
      Search <strong>Emoji &amp; Symbols</strong> or <strong>Clipboard History</strong>. Press <kbd>Enter</kbd> to paste into the app you were using, or <kbd>Ctrl</kbd> + <kbd>Enter</kbd> to copy.
    </td>
  </tr>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/images/windows/extension-manager.png" alt="Manage Extensions with switches for text tools, developer tools, web searches, Force Quit and colors">
      <h3>Pick your extensions</h3>
      Run <strong>Manage Extensions</strong> to choose your tools. Count words, clean tracking links, generate a UUID or search a favorite site. Built-in tools run on demand.
    </td>
    <td width="50%" valign="top">
      <img src="docs/images/windows/kill-background.png" alt="Force Quit showing an example background app, its executable name and its process ID">
      <h3>Find a frozen app</h3>
      Type <code>kill</code> to review apps, including tray processes. With <code>kill appname</code>, click a result or press <kbd>Enter</kbd> on a single match to end it immediately. <strong>Unsaved work will be lost.</strong>
    </td>
  </tr>
</table>

## Try these searches

| Type in Tinycast | What happens |
| --- | --- |
| `file: budget` | Search your chosen folders. Press <kbd>Space</kbd> to preview a file. |
| `timer 25m Focus` | Start a named countdown with <kbd>Enter</kbd>. |
| `15% tip on $80 split 2` | See each person’s share, including the tip. |
| `3 pm india in utc` | Convert a meeting time across time zones. |
| `slug Project Launch Notes` | Copy `project-launch-notes` with <kbd>Enter</kbd>. |
| `half left` | Move the active window to the left half of the screen. |

Press <kbd>Ctrl</kbd> + <kbd>K</kbd> on a result to see its actions. Pin a favorite with <kbd>Ctrl</kbd> + <kbd>P</kbd> or give it a shortcut of its own.

[Keyboard shortcuts](Windows/README.md#run) · [Extensions](Windows/README.md#extensions) · [Windows feature coverage](Windows/README.md#feature-coverage) · [Report a problem](https://github.com/sh1vanshgaur/tinycast-windows/issues)

## Build from source

The Windows app uses C++17, Win32, Direct2D and DirectWrite. Install Visual Studio 2019 Build Tools 16.11 or newer with **Desktop development with C++** and the **Windows 11 SDK** including C++/WinRT. From the repository root, run this in Command Prompt.

```bat
Windows\build.cmd test
```

The executable is written to `Windows\build\Tinycast.exe`. See [Build and verify](Windows/README.md#build-and-verify) for the test suites and packaging steps.

## Credits and license

Shivansh Gaur adapted [Tinycast by Abue Ammar](https://github.com/abue-ammar/tinycast/tree/6bcafac1b35302d16185a3dccc42378eaa613977) for Windows. This independent port includes the original macOS sources. Windows build 10011 was updated on December 26, 2026.

[GNU AGPL v3 or later](LICENSE) · [Third-party notices](NOTICE.md) · [WordNet license](Windows/resources/WordNet-LICENSE) · [Original macOS project](https://github.com/abue-ammar/tinycast)
