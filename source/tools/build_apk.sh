#!/usr/bin/env bash
set -euo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
build="${BUILD_DIR:-$root/build-android}"
sdk="${ANDROID_HOME:?}"
ndk="${ANDROID_NDK:?}"
tools="$(ls -d "$sdk"/build-tools/* | sort -V | tail -1)"
platform="$sdk/platforms/android-35/android.jar"
number="${BUILD_NUMBER:-1}"

cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" \
  -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static \
  -DGCN_GAME_LIBRARY=ON -DTANDEM_ANDROID_APPLICATION_ID=fr.ohana.tandem
cmake --build "$build" --target mkdd

stage="$build/apk"
rm -rf "$stage"
mkdir -p "$stage/classes" "$stage/lib/arm64-v8a"
javac -source 11 -target 11 -Xlint:-options -classpath "$platform" -d "$stage/classes" "$root"/gcn-recomp/android/*.java
"$tools/d8" --release --min-api 29 --lib "$platform" --output "$stage" $(find "$stage/classes" -name '*.class')
"$tools/aapt2" compile --dir "$root/gcn-recomp/android/res" -o "$stage/res.zip"
"$tools/aapt2" link -o "$stage/base.apk" -I "$platform" --manifest "$build/AndroidManifest.xml" \
  --min-sdk-version 29 --target-sdk-version 33 --version-code "$number" --version-name "europe-$number" "$stage/res.zip"
cp "$build/libmkdd.so" "$stage/lib/arm64-v8a/"
"$ndk"/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-readelf -d "$stage/lib/arm64-v8a/libmkdd.so" | grep -E 'NEEDED|SONAME'
"$ndk"/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-nm -D --defined-only "$stage/lib/arm64-v8a/libmkdd.so" > "$stage/symbols.txt"
while read -r symbol; do
  grep -qE " $symbol\$" "$stage/symbols.txt" || { echo "missing engine symbol: $symbol" >&2; exit 1; }
done < "$root/tools/engine-symbols.txt"
"$ndk"/toolchains/llvm/prebuilt/linux-x86_64/bin/llvm-strip --strip-unneeded "$stage/lib/arm64-v8a/libmkdd.so"
(cd "$stage" && zip -q -0 base.apk lib/arm64-v8a/libmkdd.so && zip -q base.apk classes.dex)
"$tools/zipalign" -f -P 16 4 "$stage/base.apk" "$stage/aligned.apk"
"$tools/apksigner" sign --ks "$root/tools/debug.keystore" --ks-pass pass:android --out "$build/tandem-europe.apk" "$stage/aligned.apk"
"$tools/apksigner" verify --print-certs "$build/tandem-europe.apk"
"$tools/aapt2" dump badging "$build/tandem-europe.apk" | head -20
