#!/bin/sh
# Download what the build needs. Every file is checked against a known SHA-256.
#   ./fetch_tools.sh            Android image + dex tools (enough for ./build.sh)
#   ./fetch_tools.sh toolchain  also the ARM compiler (to rebuild the C programs and modules)
#   ./fetch_tools.sh ten        only what the Android 10 image needs: smali and the ARM compiler
#   ./fetch_tools.sh kernel     also the compiler and Amazon's kernel source (to rebuild the modules)
set -eu
cd "$(dirname "$0")"
mkdir -p tools aosp/download
get() { # url sha256 file
    if [ -f "$3" ] && echo "$2  $3" | sha256sum -c --status; then return; fi
    echo "Downloading $3"
    curl -fL --retry 3 -o "$3.part" "$1"
    echo "$2  $3.part" | sha256sum -c --status || { echo "Bad checksum: $3" >&2; exit 1; }
    mv "$3.part" "$3"
}
[ "${1:-}" = ten ] || get https://dl.google.com/android/repository/sys-img/android/armeabi-v7a-22_r02.zip \
    5d8fd19b18ae70859b9c826b7c642ffe4f728ce253e5f91c883bdb912f3582d4 aosp/download/armeabi-v7a-22_r02.zip
get https://bitbucket.org/JesusFreke/smali/downloads/smali-2.5.2.jar \
    9544299578b16f771d8aa8eaefe0d3718ca03478c16f3c356f2fcf1366bfb116 tools/smali-2.5.2.jar
[ "${1:-}" = ten ] || get https://bitbucket.org/JesusFreke/smali/downloads/baksmali-2.5.2.jar \
    d3116248cce4f82ec5a31eb7f95ee75daff42ddf6eed0ab573973dc53fbad2e5 tools/baksmali-2.5.2.jar
[ "${1:-}" = ten ] || get https://github.com/testwhat/SmaliEx/releases/download/snapshot/oat2dex.jar \
    4dde05cb8d94d8c0ada51807bcf83761773c1d13f168503146313721fad1946b tools/oat2dex.jar
case "${1:-}" in ten|toolchain|kernel)
    get "https://developer.arm.com/-/media/Files/downloads/gnu-a/8.3-2019.03/binrel/gcc-arm-8.3-2019.03-x86_64-arm-linux-gnueabihf.tar.xz" \
        d4f6480ecaa99e977e3833cc8a8e1263f9eecd1ce2d022bb548a24c4f32670f5 tools/gcc-arm-8.3.tar.xz
    [ -d tools/gcc-arm-8.3 ] || { mkdir tools/gcc-arm-8.3; tar xJf tools/gcc-arm-8.3.tar.xz -C tools/gcc-arm-8.3 --strip-components=1; } ;;
esac
case "${1:-}" in kernel)
    get https://fireos-eink-src.s3.amazonaws.com/K56Dju3TlXfFvOluOdaCrnWXkK/Kindle_src_5.18.1_4417540025.tar.gz \
        b720df1c2a7ea13f19dd9d434af2f6a66d27cb6269c44de4f99d7de420258703 tools/Kindle_src_5.18.1.tar.gz
    [ -d kernel ] || { mkdir kernel; tar xzOf tools/Kindle_src_5.18.1.tar.gz gplrelease/linux-4.9.tar.gz | tar xzf - -C kernel; } ;;
esac
echo "Ready."
