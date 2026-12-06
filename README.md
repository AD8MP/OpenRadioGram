# OpenRadioGram

OpenRadioGram writes, stores and sends ARRL radiograms, ICS 213 General Messages and notes, and turns each into a PDF, plain text, WinLink text or a voice script.

This is the C++17 / Qt 6 edition. Messages are kept in one SQLite data file (`arrl_radiograms.db`).

## Features

- RadioGram, Service Message, ICS 213, ICS 213 Radiogram and Notes tabs
- PDF, text, WinLink text and a voice script for each message
- Books, the station log, ORIG / DLVD records and the NTS 2.0 delivery standard
- ICS 309 Communications Log
- Import and Export of RadioGrams, ICS 213 messages and Notes, with date ranges
- A built-in User Guide (Help > User Guide)

## Building

You need Qt 6.4 or later and CMake 3.19 or later.

```
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

See `BUILD.txt` for details, including the static Windows build.

## Windows program

`bin/OpenRadioGram.exe` is the ready-built Windows program: one file, nothing to install. Put it in a folder and run it.

## License

GNU General Public License v3.0. See `LICENSE`.

Created by David M Peterson (AD8MP) with assistance from Claude.
