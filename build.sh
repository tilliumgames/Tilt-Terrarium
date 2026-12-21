#!/bin/sh
# One-command build using Docker (Linux / macOS / Windows WSL).
docker run --rm -v "$PWD":/project -w /project devkitpro/devkitarm sh -c \
 "dkp-pacman -Sy --noconfirm --needed 3ds-dev && apt-get update -qq && apt-get install -y -qq wget unzip make && sh tools/get-tools.sh && make cia && make"
