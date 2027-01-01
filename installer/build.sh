#!/bin/sh
# Makes download/OpenRadioGram-Setup.exe from the program in download/OpenRadioGram-Windows.zip,
# so both downloads hold the same OpenRadioGram.exe. Needs: sudo apt install nsis unzip
set -eu
root=$(cd "$(dirname "$0")/.." && pwd)
version=$(sed -n 's/.*setApplicationVersion("\([0-9.]*\)").*/\1/p' "$root/src/main.cpp")
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
unzip -q "$root/download/OpenRadioGram-Windows.zip" -d "$tmp"
# The zip must be this version's (the exe holds its version number as UTF-16).
python3 - "$tmp/OpenRadioGram/OpenRadioGram.exe" "$version" <<'PY'
import sys
data = open(sys.argv[1], "rb").read()
want = "ProductVersion\0".encode("utf-16-le")
at = data.rfind(want)
if at < 0 or sys.argv[2].encode("utf-16-le") not in data[at:at + 80]:
    sys.exit("download/OpenRadioGram-Windows.zip does not hold version " + sys.argv[2])
PY
makensis -V2 -WX -DVERSION="$version" -DSOURCE="$root" -DPAYLOAD="$tmp/OpenRadioGram" \
  -DOUTFILE="$root/download/OpenRadioGram-Setup.exe" "$root/installer/OpenRadioGram.nsi"
echo "Made download/OpenRadioGram-Setup.exe $version"
