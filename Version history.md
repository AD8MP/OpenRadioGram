# OpenRadioGram version history

Rules (the same as OpenLogBook, set Dec 18, 2026): a new feature adds 1 to the middle number and resets the last; a fix or small change adds 1 to the last number. One step per request. Questions, confirmations and rebuild-only requests don't change the version.

This C++ edition started from the Python program, OpenRadioGram 1.51, so it begins at 1.51.0. The versions up to 1.63.0 were worked out afterwards (Dec 19, 2026) from the project notes and the commits on GitHub.

| Version | Date | Kind | Change |
|---|---|---|---|
| 1.51.0 | 2026-12-05 | Start | C++ / Qt 6 edition of OpenRadioGram 1.51 (Python): same features, same data file and settings |
| 1.51.1 | 2026-12-05 | Small | Wider Precedence (18) and Rec'd From / Sent To (22) boxes |
| 1.52.0 | 2026-12-05 | Feature | View > Fonts: screen text, word blocks and PDF fonts from the installed Windows fonts; PDFs embed the chosen font |
| 1.53.0 | 2026-12-06 | Feature | Files > Import / Export of RadioGrams, ICS 213 messages and Notes |
| 1.54.0 | 2026-12-06 | Feature | Every date keeps its year; year in the RadioGrams list and search; export by date range |
| 1.55.0 | 2026-12-06 | Feature | Notes: bullets, numbered lists, indent / outdent, tab spacing, undo / redo |
| 1.55.1 | 2026-12-06 | Fix | Notes: wrapped lines stay at their indent on screen |
| 1.56.0 | 2026-12-06 | Feature | View > Theme: Blue night and Blue day; Light and Dark kept |
| 1.57.0 | 2026-12-06 | Feature | View > Theme: Red, Purple and Green night and day |
| 1.57.1 | 2026-12-06 | Small | Menus: room to the left of menu items in Dark and coloured themes |
| 1.58.0 | 2026-12-07 | Feature | Map tab: US and Canada with states, provinces and ARRL NTS regions |
| 1.59.0 | 2026-12-08 | Feature | Map tab: Maidenhead grid squares (fields, squares, subsquares) |
| 1.60.0 | 2026-12-08 | Feature | Map: US counties; wider address boxes; Receive Book layout |
| 1.60.1 | 2026-12-08 | Small | Map: darker county lines |
| 1.60.2 | 2026-12-08 | Small | RadioGram tab: message text area 7% taller |
| 1.60.3 | 2026-12-08 | Fix | Splash stays on top of the main window for the full 5 seconds |
| 1.60.4 | 2026-12-08 | Small | Splash: a click closes it for good |
| 1.60.5 | 2026-12-08 | Small | User Guide: new section on the Service Message and ICS 213 Radiogram tabs |
| 1.61.0 | 2026-12-09 | Feature | View > Fonts > Screen text by tab |
| 1.62.0 | 2026-12-09 | Feature | Fonts by tab: screen text and input boxes / word blocks set apart |
| 1.63.0 | 2026-12-09 | Feature | Fonts redone: Program fonts, then Labels, Fields and word blocks, List and PDF for each tab |
| 1.64.0 | 2026-12-19 | Feature | New radiograms get the next message number for My Station this year; Duplicate and Service messages too |
| 1.65.0 | 2026-12-19 | Feature | Nets tab: a list of US traffic nets (region, state, name, acronym, frequency, mode, start time in UTC or local zone with your time, days, checked in, notes), about 350 nets to start |
| 1.66.0 | 2026-12-19 | Feature | Nets tab: Status (Confirmed / Not heard; set from the note's C and NH marks); pick several nets; Export selected, shown or all nets to CSV or PDF |
| 1.67.0 | 2026-12-19 | Feature | Nets tab: nets on now (up to 30 minutes after the start) in green, nets starting within the hour in blue, checked every minute |
| 1.68.0 | 2026-12-19 | Feature | Nets tab: regions listed as 1RN to 12RN with their area (e.g. 8RN / EAN), sorted by number; net list updated to the RRI list of Nov 6, 2026; Region 11 (Eastern Canada) and other Canadian nets added |
| 1.69.0 | 2026-12-19 | Feature | Nets tab: starred nets with a reminder (and sound) before they start; check-in log for each net; On now / Next 2 hours and Starred only filters; web page box with Open; Show on map; RadioGram Station log Net boxes pick from the net list |
| 1.70.0 | 2026-12-19 | Feature | Nets tab: Check sources gets the newest net list (download/nets.json on GitHub), shows the changes, updates boxes you never changed, adds new nets, and adds a dated line to each changed net's notes |
| 1.70.1 | 2026-12-19 | Change | Nets tab: Status adds NTS Confirmed and Non-NTS Net; list columns and boxes fit their longest entry +25%, Notes (now beside the boxes) gets the rest |
| 1.70.2 | 2026-12-20 | Small | Linux download (download/OpenRadioGram-Linux.zip, an AppImage); its data file is kept beside the AppImage |
| 1.71.0 | 2026-12-20 | Feature | Wildcards in every search box (RadioGrams, ICS 213 and Notes lists, Nets Find, User Guide, ARL Numbered Texts): % = zero or more characters, ? = one character |
| 1.71.1 | 2026-12-20 | Small | Faster and smaller: system time-zone name looked up once an hour (Nets list), search patterns built once, map county outlines made on first zoom, built-in splash stored at 900 px (shown at the same size), unused code dropped at link time. Start-up about twice as fast |
| 1.72.0 | 2026-12-21 | Feature | Files > Restore Backup...: pick a backup from the Auto Backup and Backup folders (or Browse), with its date, kind and record counts; your current data is saved first as a "Before restore" backup |
| 1.72.1 | 2026-12-26 | Small | New logo to match OpenLogBook: the AD8MP globe takes the place of the diamond, in the opening picture and the program icon (icon now holds every size from 16 to 256 px) |
