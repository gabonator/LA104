#!/bin/bash
# prepares filesystem for DS203HD (DS203 with 8 MB disk / 4 KB sectors, e.g. HW 2.72), all files should be copied into the device root
# contains latest and most useful applications to show capabilities of LA104

# at first run build_full.sh
FROM=../build/apps
TO=../build/image_ds203hd/

rm -rf $TO
mkdir $TO

(
  set -e
  cp $FROM/29fileman_ds203hd.elf $TO/shell.elf
  cp $FROM/21mplayh.elf $TO/midiplay.elf
  cp ../apps_featured/test21_midiplay/midi/laisla.mid $TO/laisla.mid
  cp $FROM/61devin.elf $TO/devinfo.elf
  cp $FROM/63ws_2hd.elf $TO/leds.elf
  cp $FROM/69webohd.elf $TO/webosc.elf
  cp $FROM/58gminhd.elf $TO/miniosc.elf
  cp $FROM/60gagen0.elf $TO/minigen.elf
  cp $FROM/99cube03.elf $TO/demo3d.elf
  # command pipe for host control over USB disk (os_host/python/ds203pipe.py)
  printf 'PIPE 0 none\n' > $TO/pipe.sys
  truncate -s 4096 $TO/pipe.sys
  # official fw not ported yet!        	
)

if [ $? -eq 1 ]; then
  echo [ERROR] File not found
  exit 1
fi

cd $TO
rm ds203hdapps.zip > /dev/null 2> /dev/null
zip -r ../ds203hdapps.zip *

if [ $? -eq 1 ]; then
  echo [ERROR] Compression failure
  exit 1
fi

echo [DONE] Packaging finished
