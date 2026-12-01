#!/bin/sh
# Packages DioramaPainter.elf into an installable DioramaPainter.cia.
# Needs bannertool and makerom on PATH. Run from the project folder.
set -e
TARGET=DioramaPainter
mkdir -p build

bannertool makebanner -i cia/banner.png -a cia/banner.wav -o build/banner.bnr
bannertool makesmdh -s "Diorama Painter" -l "Layered 3D painting with motion" \
    -p "Diorama Painter" -i cia/icon.png -o build/icon.icn

makerom -f cia -o "$TARGET.cia" -elf "$TARGET.elf" -rsf cia/app.rsf -target t -exefslogo \
    -icon build/icon.icn -banner build/banner.bnr -logo cia/logo.bcma.lz \
    -major 1 -minor 0 -micro 0 \
    -DAPP_TITLE="Diorama" -DAPP_PRODUCT_CODE="CTR-H-DIOR" -DAPP_UNIQUE_ID="0xD1A70" \
    -DAPP_SYSTEM_MODE="64MB" -DAPP_SYSTEM_MODE_EXT="Legacy" -DAPP_CATEGORY="Application" \
    -DAPP_USE_ON_SD="true" -DAPP_MEMORY_TYPE="Application" -DAPP_CPU_SPEED="268MHz" \
    -DAPP_ENABLE_L2_CACHE="false" -DAPP_VERSION_MAJOR="1" -DAPP_ENCRYPTED="false"

echo "built ... $TARGET.cia"
