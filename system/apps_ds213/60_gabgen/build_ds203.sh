#https://developer.arm.com/open-source/gnu-toolchain/gnu-rm/downloads


mkdir -p build
cd build

arm-none-eabi-g++ -Os -Werror -fno-common -mcpu=cortex-m3 -mthumb -msoft-float -fno-exceptions -fno-rtti -fno-threadsafe-statics -Wno-psabi -MD -D DS203 -D ENABLE_REMOTE -D _ARM -D STM32F10X_HD -c \
  ../source/main.cpp \
  ../source/RemoteGen.cpp \
  ../../common/remote/remote.cpp \
  ../source/MainWnd.cpp \
  ../source/ToolBar.cpp \
  ../source/Shapes.cpp \
  ../source/Settings.cpp \
  ../source/Generator/Core/CoreGenerator.cpp \
  ../source/Generator/Edit/MenuGenEdit.cpp \
  ../source/Generator/Main/MenuGenMain.cpp \
  ../source/Framework/MyUtils.cpp \
  ../source/Framework/Lcd.cpp \
  ../../../os_host/source/framework/Wnd.cpp \
  ../../../os_host/source/framework/Utils.cpp \
  ../../../os_host/source/framework/Serialize.cpp \
  ../../../os_host/source/gui/Controls.cpp \
  -I../../../os_library/include/ \
  -I../source/

# USB remote control (ENABLE_REMOTE): CDC serial port, see ../common/remote/remote.h
arm-none-eabi-gcc -Os -Werror -fno-common -mcpu=cortex-m3 -mthumb -msoft-float -fno-exceptions -DSTM32F1 -DDS203 -D _ARM -D STM32F10X_HD -c \
  ../../../apps_featured/69_webusbosc/source/v3/webusb/webusb.c \
  ../../../apps_featured/69_webusbosc/source/v3/webusb/opencm3.c \
  -I../../../os_library/include/ || exit 1

arm-none-eabi-gcc -fPIC -mcpu=cortex-m3 -mthumb -o output.elf -nostartfiles -T ../source/app.lds \
  ./ToolBar.o \
  ./main.o ./RemoteGen.o ./remote.o ./webusb.o ./opencm3.o \
  ./MainWnd.o \
  ./Wnd.o \
  ./Utils.o \
  ./Shapes.o \
  ./MyUtils.o ./Lcd.o \
  ./Settings.o ./Controls.o ./Serialize.o \
  ./CoreGenerator.o ./MenuGenEdit.o ./MenuGenMain.o \
  -lbios_ds203 -L../../../os_library/build -lm



arm-none-eabi-objdump -d -S output.elf > output.asm
arm-none-eabi-readelf -all output.elf > output.txt

find . -type f -name '*.o' -delete
find . -type f -name '*.d' -delete

../../../../tools/elfstrip/elfstrip output.elf 60gagen0.elf

nm --print-size --size-sort -gC output.elf | grep " B " > symbols_ram.txt
nm --print-size --size-sort -gC output.elf | grep " T " > symbols_rom.txt
nm --print-size --size-sort -gC output.elf > symbols_all.txt
#cat symbols_all.txt | grep _address
#objdump -s -j .dynamic output.elf
