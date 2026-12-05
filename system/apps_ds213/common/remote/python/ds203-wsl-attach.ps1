# Attach the DS203 remote mode serial device (USB 1209:db42) to WSL2 and
# re-attach it automatically after every restart / app switch of the device.
# The USB disk (0483:5720) stays on Windows.
#
# Requires usbipd-win (winget install usbipd).
# Once, in an administrator PowerShell:   usbipd bind --hardware-id 1209:db42
#   (the device must be connected in remote mode at that time)
# Then run this script (no admin needed); keep the window open, or start it
# hidden at logon with the Task Scheduler:
#   powershell -WindowStyle Hidden -File ds203-wsl-attach.ps1

usbipd attach --wsl --hardware-id 1209:db42 --auto-attach
