#!/bin/sh
set -eu
xxd -i page.html > page.h
A=Mixxx-Pilot.app/Contents
rm -rf Mixxx-Pilot.app && mkdir -p $A/MacOS $A/Resources
clang -Wall -Wno-deprecated-declarations -O2 -fobjc-arc -arch x86_64 -arch arm64 -mmacosx-version-min=11.0 \
  main.m server.c -framework AppKit -framework CoreMIDI -framework CoreFoundation -o $A/MacOS/Mixxx-Pilot
cp Info.plist $A/ && cp mapping/* $A/Resources/
codesign --force -s - Mixxx-Pilot.app
