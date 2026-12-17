#!/bin/sh
# Builds and runs the PC simulator: the real UI, gesture and storage code with
# scripted input. Prints pass/fail checks and writes screenshots to sim/out/.
# Needs g++, python3 with Pillow, and the libraries PlatformIO fetches
# (run "pio run" or "pio pkg install" once first).
set -e
cd "$(dirname "$0")"
ROOT=..
LIBS=$ROOT/.pio/libdeps/t-display-s3
LGFX=$LIBS/LovyanGFX/src
[ -d "$LGFX" ] || { echo "Run 'pio pkg install' first (LovyanGFX not found in $LIBS)"; exit 1; }
B=build
mkdir -p $B/src $B/obj
# A private copy of the sources, so the stubs in sim/stubs are found instead
# of the hardware headers. The simulator hooks are appended to main.cpp.
for f in main.cpp gesture.cpp storage.cpp paginate.cpp app.h config.h gesture.h appass.h paginate.h; do cp $ROOT/src/$f $B/src/; done
cat hooks.inc >> $B/src/main.cpp
printf '#pragma once\n#define FW_BUILD_NUM 0\n#define FW_GIT_SHA "sim"\n#define FW_GIT_DIRTY 0\n#define FW_BUILD_DATE "simulator"\n' > $B/src/build_info.h
INC="-Istubs -I$B/src -I$LGFX -I$LIBS/ArduinoJson/src"
FLAGS="-std=gnu++17 -O1 -w -DLGFX_USE_V1 -DLGFX_LINUX_FB"
# LovyanGFX is compiled once and cached.
if [ ! -f $B/obj/lgfx.a ]; then
  echo "Compiling LovyanGFX for the PC (first run only)..."
  for f in $LGFX/lgfx/v1/*.cpp $LGFX/lgfx/v1/misc/*.cpp $LGFX/lgfx/v1/platforms/framebuffer/common.cpp $LGFX/lgfx/v1/panel/Panel_Device.cpp; do
    g++ $FLAGS -I$LGFX -c "$f" -o "$B/obj/$(basename "$f").o"
  done
  for f in $LGFX/lgfx/utility/*.c $LGFX/lgfx/Fonts/efont/*.c $LGFX/lgfx/Fonts/IPA/*.c; do gcc -O1 -w -I$LGFX -c "$f" -o "$B/obj/$(basename "$f").o"; done
  ar rcs $B/obj/lgfx.a $B/obj/*.o
fi
g++ $FLAGS $INC sim.cpp $B/src/main.cpp $B/src/gesture.cpp $B/src/storage.cpp $B/src/paginate.cpp $B/obj/lgfx.a -o $B/sim
rm -rf out out_empty
./$B/sim out
./$B/sim out_empty empty
mv out_empty/*.ppm out/ && rm -rf out_empty
python3 - <<'PY'
import glob, os
from PIL import Image
for p in sorted(glob.glob("out/*.ppm")):
    im = Image.open(p)
    im.resize((im.width * 2, im.height * 2), Image.NEAREST).save(p[:-4] + ".png")
    os.remove(p)
print("Screenshots in sim/out/")
PY
