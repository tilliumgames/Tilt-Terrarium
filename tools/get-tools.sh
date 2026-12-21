#!/bin/sh
# Downloads makerom + bannertool (Linux x86_64) into tools/bin
set -e
mkdir -p tools/bin && cd tools/bin
wget -q https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.18.4/makerom-v0.18.4-ubuntu_x86_64.zip -O makerom.zip
unzip -o -q makerom.zip
wget -q https://github.com/Steveice10/bannertool/releases/download/1.2.0/bannertool.zip -O bannertool.zip
unzip -o -q bannertool.zip -d bt
cp bt/linux-x86_64/bannertool .
chmod +x makerom bannertool
echo "tools ready"
