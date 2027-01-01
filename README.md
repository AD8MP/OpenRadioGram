# OpenRadioGram

OpenRadioGram writes, stores and sends ARRL radiograms, ICS 213 General Messages and notes, and turns each into a PDF, plain text, WinLink text or a voice script.

## Download and run

### Windows

You need 64-bit Windows 10 or 11. Use the installer or the zip; both hold the same program.

**Installer**

1. Download **[OpenRadioGram-Setup.exe](https://github.com/AD8MP/OpenRadioGram/raw/main/download/OpenRadioGram-Setup.exe)** (about 10 MB) and run it. It needs no administrator rights and adds Start menu and desktop shortcuts.
2. If you already use OpenRadioGram, choose the folder it is in now, so it finds your messages. Otherwise keep the folder shown. The program keeps its data file (`arrl_radiograms.db`) in the same folder; the Start menu has a shortcut to it.
3. Start OpenRadioGram and enter your call sign and address under **Options > My Station...**.

To remove it, use **Windows Settings > Apps**. Your messages, PDFs, backups and settings are kept.

**Zip, nothing to install**

1. Download **[OpenRadioGram-Windows.zip](https://github.com/AD8MP/OpenRadioGram/raw/main/download/OpenRadioGram-Windows.zip)** (about 13 MB). It holds only what you need to run the program: `OpenRadioGram.exe`, a short `README.txt` and the license.
2. Unzip it into a folder of your own, such as `Documents\OpenRadioGram`. Don't use `Program Files`: the program keeps its data file (`arrl_radiograms.db`) beside itself.
3. Run `OpenRadioGram.exe`. It is one file, with no DLLs.
4. Enter your call sign and address under **Options > My Station...**. New radiograms then start with your station's next message number.

The program is not signed, so Windows may show "Windows protected your PC" the first time. Choose **More info > Run anyway** if you trust the download.

Choose **Help > User Guide** in the program for the full guide.

### Linux

You need a 64-bit PC with a recent Linux: Ubuntu 24.04 or newer, Linux Mint 22+, Debian 13 or Fedora 40+ (glibc 2.39 or newer).

1. Download **[OpenRadioGram-Linux.zip](https://github.com/AD8MP/OpenRadioGram/raw/main/download/OpenRadioGram-Linux.zip)** (about 30 MB). It holds `OpenRadioGram-x86_64.AppImage`, a short `README.txt` and the license.
2. Unzip it into a folder of your own, such as `~/OpenRadioGram`. The data file (`arrl_radiograms.db`) is kept beside the AppImage.
3. Run `OpenRadioGram-x86_64.AppImage`. It is one file, with nothing to install. If it won't start, make it executable first: `chmod +x OpenRadioGram-x86_64.AppImage`.
4. If you see an error about FUSE, install `libfuse2` (on Ubuntu 24.04: `sudo apt install libfuse2t64`), or run it with `--appimage-extract-and-run`.

The same `arrl_radiograms.db` works on Windows and Linux.

### Updating

Close OpenRadioGram. On Windows, run the newest `OpenRadioGram-Setup.exe`. If you use the zip or Linux, replace `OpenRadioGram.exe` (or the AppImage) with the new one. Either way, your messages are in `arrl_radiograms.db` and are not touched.

## What it does

- RadioGram, Service Message, ICS 213, ICS 213 Radiogram, Notes, Map and Nets tabs
- Nets tab: a running list of about 350 US traffic nets (NTS area, region and state nets and more) with times shown in your own time zone
- Message numbers filled in for you: the next number for your station this year
- PDF, text, WinLink text and a voice script for each message
- Books, the station log, ORIG / DLVD records and the NTS 2.0 delivery standard
- ICS 309 Communications Log
- Import and Export of RadioGrams, ICS 213 messages and Notes, with date ranges
- Backup, Auto Backup and Restore Backup (pick from a list, your current data is kept first)
- Map of the ARRL NTS regions, US counties and Maidenhead grid squares
- Themes and fonts for each tab

## Change the program

The source is C++17 with Qt 6 Widgets. Get it with **Code > Download ZIP** above, or:

```
git clone https://github.com/AD8MP/OpenRadioGram.git
```

You need Qt 6.4 or later and CMake 3.19 or later:

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

See [`BUILD.txt`](BUILD.txt) for details, including the one-file static Windows build.

| Folder or file | What it holds |
|---|---|
| `src` | The program's source code |
| `consts.json` | Constant tables and the User Guide text; built in as `src/consts_data.cpp` |
| `resources` | Icon, splash picture and Windows version details |
| `third_party/sqlite` | SQLite, built into the program |
| `tools` | Scripts that make the built-in splash picture, map data and starting nets list (`parse_rri.py`, `merge.py`) |
| `installer` | The Windows installer script (NSIS) and `build.sh`, which builds it |
| `download` | The ready-built Windows installer and the Windows and Linux programs, zipped (not needed to change the program) |
| `tests` | Checks of the C++ rules and formats against the Python program |
| [`Version history.md`](Version%20history.md) | What changed in each version |

## License

GNU General Public License v3.0. See [LICENSE](LICENSE). Copyright (C) 2026 AD8MP.

Map data: Natural Earth (public domain). The database is [SQLite](https://sqlite.org) (public domain).

Created by David M Peterson (AD8MP) with assistance from Claude.

## Net list

`download/nets.json` is the traffic-net list the Nets tab's **Check sources** button reads. Rebuild it with `tools/parse_rri.py`, `tools/merge.py` (plus `tools/extra_nets.json`) and `tools/make_nets_json.py`.
