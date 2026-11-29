#!/usr/bin/env bash
# A new app of your own with Kompoz (Bash 4+): a folder with a CMakeLists.txt that finds the Kompoz
# scripts/kompoz-install-*.sh installed (find_package), a main.cpp with a first screen, built and opened.
set -eo pipefail
lang=en
trmsg(){ if [[ $lang == tr ]]; then printf '%s' "$2"; else printf '%s' "$1"; fi; }
say(){ trmsg "$1" "$2"; printf '\n'; }
ask(){ local a; while true; do printf '%s %s ' "$(trmsg "$1" "$2")" "$(trmsg '[y/N]' '[e/H]')" >&2; read -r a || exit 1; case ${a,,} in y|yes|e|evet) return 0;; n|no|h|hayır|hayir|'') return 1;; esac; done; }
readval(){ printf '%s ' "$(trmsg "$1" "$2")" >&2; read -r REPLY || exit 1; }
say 'A new Kompoz app' 'Yeni bir Kompoz uygulaması'
# What scripts/kompoz-install-*.sh saved: where Kompoz is installed, and the compilers it was built with.
KOMPOZ_PREFIX=''; CXX_SAVED=''; CC_SAVED=''
setup=${XDG_CONFIG_HOME:-$HOME/.config}/kompoz/setup.env
if [[ -f $setup ]]; then
 while IFS='=' read -r key value; do
  case $key in KOMPOZ_PREFIX) KOMPOZ_PREFIX=$value;; CXX) CXX_SAVED=$value;; CC) CC_SAVED=$value;; esac
 done < "$setup"
fi
installed(){ compgen -G "$1/lib*/cmake/kompoz/kompozConfig.cmake" >/dev/null; }
while ! [[ -n $KOMPOZ_PREFIX ]] || ! installed "$KOMPOZ_PREFIX"; do
 [[ -z $KOMPOZ_PREFIX ]] || say "Kompoz is not installed in $KOMPOZ_PREFIX." "Kompoz $KOMPOZ_PREFIX içinde kurulu değil."
 say 'Install it first with scripts/kompoz-install-en.sh, or say where it is installed.' 'Önce scripts/kompoz-install-tr.sh ile kurun ya da nereye kurulu olduğunu söyleyin.'
 readval "Kompoz's install folder (empty: exit):" "Kompoz'un kurulu olduğu klasör (boş: çıkış):"; [[ -n $REPLY ]] || exit 1; KOMPOZ_PREFIX=${REPLY/#\~/$HOME}
done
printf '%s: %s\n' "$(trmsg 'Kompoz' 'Kompoz')" "$KOMPOZ_PREFIX"
# The compilers: the ones Kompoz was built with (another may not link with it), else the system's.
cxx=${CXX_SAVED:-${CXX:-c++}}; cc=${CC_SAVED:-${CC:-}}
if ! command -v "$cxx" >/dev/null; then say "The compiler $cxx is not there: run scripts/kompoz-install-en.sh again." "$cxx derleyicisi yok: scripts/kompoz-install-tr.sh betiğini yeniden çalıştırın."; exit 1; fi
while true; do
 readval "The app's name (letters, digits, - and _; empty: myapp):" 'Uygulamanın adı (harf, rakam, - ve _; boş: myapp):'; name=${REPLY:-myapp}
 [[ $name =~ ^[A-Za-z][A-Za-z0-9_-]*$ ]] && break
 say 'Start with a letter, then only letters, digits, - and _.' 'Bir harfle başlayın, sonra yalnızca harf, rakam, - ve _ kullanın.'
done
while true; do
 readval "Its folder (empty: $PWD/$name):" "Klasörü (boş: $PWD/$name):"; dir=${REPLY:-$PWD/$name}; dir=${dir/#\~/$HOME}
 if [[ -e $dir && ( ! -d $dir || -n $(ls -A "$dir" 2>/dev/null) ) ]]; then say 'That folder is not empty: choose another.' 'O klasör boş değil: başka birini seçin.'; continue; fi
 break
done
mkdir -p "$dir"
# (Kompoz in your home folder is written as $ENV{HOME}/...: the project still finds it in another user's)
hint=$KOMPOZ_PREFIX; [[ $hint == "$HOME"/* ]] && hint="\$ENV{HOME}/${hint#"$HOME"/}"
cat > "$dir/CMakeLists.txt" <<EOF
cmake_minimum_required(VERSION 3.24)
project($name LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)

# Kompoz, installed by scripts/kompoz-install-*.sh (found in CMAKE_PREFIX_PATH too).
find_package(kompoz 0.1 REQUIRED PATHS "$hint")

add_executable($name main.cpp)
target_link_libraries($name PRIVATE kompoz::app)
kompozable($name)         # its sources through kompozc: @Kompozable functions in Kotlin's syntax
kompoz_copy_assets($name) # the fonts and the licenses next to the program
EOF
cat > "$dir/main.cpp" <<EOF
#include <kompoz/kompoz.hpp>

using namespace kompoz;

@Kompozable
fun Counter() {
    var count by remember { mutableStateOf(0) }

    Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text("Count: \$count", style = MaterialTheme.typography.titleLarge)
        Button(onClick = { count++ }) { Text("Add") }
    }
}

kompoz::Application kompoz::createApplication(int, char**) {
    return {.title = "$name", .content = [] { MaterialTheme(lightColorScheme(), [] { Counter(); }); }};
}
EOF
printf 'build/\ncmake-build-*/\n' > "$dir/.gitignore"
say "Made $dir: CMakeLists.txt, main.cpp, .gitignore." "$dir oluşturuldu: CMakeLists.txt, main.cpp, .gitignore."
compilers=(CXX="$cxx"); [[ -z $cc ]] || compilers+=(CC="$cc")
env "${compilers[@]}" cmake -S "$dir" -B "$dir/build" -DCMAKE_BUILD_TYPE=Debug \
 || { say 'Configuring failed: the messages above say why.' 'Yapılandırma başarısız: yukarıdaki iletiler nedenini söylüyor.'; exit 1; }
cmake --build "$dir/build" -j "$(nproc)" \
 || { say 'Building failed: the messages above say why.' 'Derleme başarısız: yukarıdaki iletiler nedenini söylüyor.'; exit 1; }
say "Built: $dir/build/$name" "Derlendi: $dir/build/$name"
if [[ -n $WAYLAND_DISPLAY || -n $DISPLAY ]] && ask 'Open it now (close its window to go on)?' 'Şimdi açılsın mı (devam etmek için penceresini kapatın)?'; then "$dir/build/$name" || true; fi
say 'Next: change main.cpp, then build and open it again:' 'Sırada: main.cpp dosyasını değiştirin, sonra yeniden derleyip açın:'
printf '  cmake --build %q && %q\n' "$dir/build" "$dir/build/$name"
