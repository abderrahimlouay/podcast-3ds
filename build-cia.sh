#!/bin/sh
# Packs build-3ds/podcast-3ds.elf as build-3ds/podcast-3ds.cia, for the HOME menu. Run build.sh first. The two tools are fetched once.
set -e
root=$(cd "$(dirname "$0")" && pwd)
cd "$root/build-3ds"
mkdir -p tools/bannertool
fetch() { # url file sha256
    [ -f "tools/$2" ] || curl -fL --max-time 60 -o "tools/$2" "$1"
    echo "$3  tools/$2" | sha256sum -c --quiet -
}
fetch https://github.com/3DSGuy/Project_CTR/releases/download/makerom-v0.19.0/makerom-v0.19.0-ubuntu_x86_64.zip \
    makerom.zip 287b809dec064e0ad597e3d272c49ecb7eed41693d5ee6fef9d8a8aa24c2497e
fetch https://github.com/carstene1ns/3ds-bannertool/releases/download/1.2.3/bannertool-1.2.3-linux.tar.gz \
    bannertool.tar.gz 748519d200519db18e9fd00c332ac32f5411e41230258291e89953a76c1f7155
unzip -qo tools/makerom.zip -d tools/makerom
tar xzf tools/bannertool.tar.gz -C tools/bannertool --strip-components=1
chmod +x tools/makerom/makerom tools/bannertool/bannertool
python3 -c 'import wave
w = wave.open("silence.wav", "wb")
w.setnchannels(2); w.setsampwidth(2); w.setframerate(22050)
w.writeframes(bytes(4 * 11025)); w.close()'
tools/bannertool/bannertool makebanner -i "$root/assets/banner.png" -a silence.wav -o podcast.bnr >/dev/null
tools/bannertool/bannertool makesmdh -s "Podcast 3DS" -l "Podcast 3DS: listen to podcasts" -p "abderrahimlouay" -i "$root/assets/icon.png" -o podcast.icn >/dev/null
cd "$root" # the RomFS path in app.rsf starts here
build-3ds/tools/makerom/makerom -f cia -o build-3ds/podcast-3ds.cia -elf build-3ds/podcast-3ds.elf -rsf assets/app.rsf \
    -icon build-3ds/podcast.icn -banner build-3ds/podcast.bnr -target t -exefslogo
ls -l build-3ds/podcast-3ds.cia
