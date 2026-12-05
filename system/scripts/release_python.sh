#!/bin/bash
# collects the host side Python tools into build/python
TO=../build/python
mkdir -p $TO
set -e
cp ../os_host/python/ds203pipe.py $TO/                      # USB disk pipe: run apps, keys, reset (DS203HD firmware)
cp ../apps_shell/test29_fileman/python/ds203run.py $TO/     # touch-to-run, needs the shell on screen
cp ../apps_ds213/common/remote/python/ds203remote.py $TO/   # SCPI remote control of miniosc / minigen
cp ../apps_featured/69_webusbosc/python/ds203ctl.py $TO/    # webosc protocol client
cp ../apps_ds213/common/remote/python/99-ds203.rules $TO/   # udev rules: /dev/ds203-miniosc, ...
cp ../apps_ds213/common/remote/python/ds203-wsl-attach.ps1 $TO/  # WSL2: auto attach with usbipd-win
cp ../os_host/python/readme.md $TO/readme_pipe.md                 # usage: remote access to the shell
cp ../apps_ds213/common/remote/readme.md $TO/readme_remote.md      # usage: miniosc / minigen remote control
# links between the two readmes inside build/python
sed -i "s#(../../apps_ds213/common/remote/readme.md)#(readme_remote.md)#" $TO/readme_pipe.md
sed -i "s#(../../../os_host/python/readme.md)#(readme_pipe.md)#" $TO/readme_remote.md
chmod +x $TO/*.py
echo "[DONE] Python tools in $TO"
