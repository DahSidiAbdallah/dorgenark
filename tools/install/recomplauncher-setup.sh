#!/bin/sh
# Dorgenark: the setup step RecompLauncher runs on Linux (recomplauncher.json,
# prepare), where recomplauncher-setup.bat is Windows'. install.sh does the
# work: with the build tools on the PATH here, else in a distrobox container.
#
# RecompLauncher runs it without a window and reads the lines printed here:
# "progress <0-1> <text>" moves its bar, "wrong-input game <reason>" sends the
# player back to pick another disc image, and the last lines before a code
# other than 0 are the reason shown. The whole output goes to install.log.
cd "$(dirname "$(readlink -f "$0")")/../.." || exit 1

iso=
for arg; do
    case "$arg" in --iso=*) iso=${arg#--iso=} ;; esac
done
stamp=build/recomplauncher-build.txt
revision=$(cat REVISION 2>/dev/null)
revision=${revision:-local}

if [ "$revision" != local ] && [ -x build/game/src/roguegalaxy ] && [ "$(cat "$stamp" 2>/dev/null)" = "$revision" ]; then
    echo "progress 1 Already built"
    exit 0
fi
out=
[ -e disc/manifest.json ] && [ -e disc/SCUS_974.90 ] && out=1
if [ -z "$out" ] && ! [ -f "$iso" ]; then
    echo "wrong-input game The game needs your disc image again to finish its setup."
    exit 1
fi

mkdir -p build
# Gone while the build runs: a stopped build never counts as done.
rm -f "$stamp" build/setup-code
echo "progress 0.02 Getting ready"
set --
[ -z "$out" ] && set -- "--iso=$iso"
{
    RG_NO_WINDOW=1 sh install.sh "$@" </dev/null 2>&1
    echo $? >build/setup-code
} | tee install.log | while IFS= read -r line; do
    # setup.py's stage lines ("== ...") move the bar.
    case "$line" in
        "== Creating the build container"*) echo "progress 0.03 Making a place to build in" ;;
        "== Installing the build tools"*) echo "progress 0.05 Getting the build tools" ;;
        "== verify"*) echo "progress 0.12 Checking your disc image" ;;
        "== extract"*) echo "progress 0.15 Extracting your disc image" ;;
        "== patches/ps2recomp"*) echo "progress 0.25 Building the recompiler" ;;
        "== recompile"*) echo "progress 0.35 Translating the game's code" ;;
        "== configure build/game"*) echo "progress 0.6 Building the game (20 minutes to an hour)" ;;
    esac
done
code=$(cat build/setup-code 2>/dev/null)
rm -f build/setup-code

if [ "$code" != 0 ] || ! [ -x build/game/src/roguegalaxy ]; then
    if grep -q "the dump is not the one this project supports" install.log; then
        echo "wrong-input game This disc image is not the USA Rogue Galaxy disc (SCUS-97490) the game supports."
        exit 1
    fi
    if grep -q "^Error: Missing build tools" install.log; then
        echo "The game is built on this PC, and that needs distrobox (with podman), or the build tools themselves."
        echo "Install distrobox from your system's software store, then run the setup again."
        grep -A4 "^Error: Missing build tools" install.log
        exit 1
    fi
    tail -n 6 install.log
    echo "The build stopped (code $code). The full output is in $(pwd)/install.log. Run the setup again to continue from where it stopped."
    exit 1
fi
printf '%s\n' "$revision" >"$stamp" || exit 1
echo "progress 1 Built"
