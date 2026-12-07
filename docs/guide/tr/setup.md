# Kurulum

Kompoz'u derleyin, kendi CMake projenize ekleyin ve uygulamanızı Linux, Windows, macOS, Android ve web'de çalıştırın.

## Buradan başlayın: hiçbir şey yokken kendi uygulamanıza

Bu bölüm Kompoz'u hiç derlememiş olanlar için. Yavaş gider, her seferinde küçük bir adım atar; işi de iki betik sizin yerinize yapar. Linux içindir (Arch, Debian, Ubuntu, Fedora ve onlardan türeyen sistemler); Windows, macOS, Android ve web için [Platformlar](#platformlar) bölümüne bakın.

Yapacaklarınız:

1. Bir terminal açmak.
2. Tek bir komut çalıştırmak. Size birkaç soru sorar, her şeyi hazırlar ve Kompoz'un vitrin uygulamasını gösterir.
3. İkinci bir komut çalıştırmak. Kendi uygulamanızı oluşturur ve açar.
4. Uygulamanızı değiştirip değişikliği görmek.

### Adım 1: bir terminal açın

Terminal, tıklamak yerine komut yazdığınız bir penceredir. **Ctrl+Alt+T**'ye basın ya da uygulamalarınızda "Terminal"i arayın. İmlecin yanıp söndüğü bir pencere açılır: işte o.

### Adım 2: kurucuyu çalıştırın

Bu satırı kopyalayın, terminale yapıştırın (**Ctrl+Shift+V**) ve **Enter**'a basın:

```bash
bash <(curl -fsSL https://raw.githubusercontent.com/kasimtmc/kompoz/main/scripts/kompoz-install-tr.sh)
```

Kompoz'un kurucusunu GitHub'dan alır ve başlatır. (Terminal `curl: command not found` derse önce curl'ü kurun: Debian ve Ubuntu'da `sudo apt install curl`, Fedora'da `sudo dnf install curl`, Arch'ta `sudo pacman -S curl`. Kompoz'un klasörü zaten sizdeyse onun yerine içindeki `scripts/kompoz-install-tr.sh`'yi çalıştırın.)

Kurucu soruları teker teker sorar. Bir sayıyla ya da `e` (evet) veya `h` (hayır) ile cevap verip **Enter**'a basın. Yalnızca **Enter**'a basmak hayır demektir. Siz evet demeden hiçbir şey değişmez. Emin değilseniz şöyle cevap verin:

| Kurucu sorar | Siz cevap verirsiniz | Anlamı |
|---|---|---|
| Derleyici | `1`, sonra `auto` | Derleyici kodu açabileceğiniz bir programa çevirir. Sisteminizden gelen GCC iyi bir seçimdir. |
| Derleyici seçimini onaylıyor musunuz? | `e` | |
| Hedef | `1` | Linux masaüstü: bu bilgisayarda pencere açan uygulamalar. |
| HarfBuzz kurulsun mu? | `e` | Metin her dilde doğru görünür. |
| Linux arka ucu | `3` | Hem Wayland hem X11: uygulamalarınız her türlü masaüstü oturumunda açılır. |
| libcurl, libwebp, libturbojpeg, D-Bus | her birine `e` | İnternetten resimler, WebP ve JPEG resimleri, masaüstünüzün renkleri ve koyu modu. |
| GStreamer kurulsun mu? | `e` | Uygulamalarınızda videolar oynar. |
| Kurulum başlatılsın mı? | `e` | Şimdi paketleri kurar. Parolanızı sorar (bu `sudo`'dur): yazıp **Enter**'a basın. Yazarken göremezsiniz: bu normal. |
| Kompoz GitHub'dan şimdi indirilsin mi? | `e`, sonra **Enter** | Kompoz, ev klasörünüzde `kompoz` adlı bir klasöre konur. |
| Kompoz ve showcase'i şimdi derlensin mi? | `e` | Birkaç dakika sürer. Çok fazla yazı akar: bu normal. |
| Showcase şimdi açılsın mı? | `e` | Bir pencere açılır: Kompoz'un tüm bileşenlerinin olduğu vitrin uygulaması. Göz gezdirin, sonra devam etmek için kapatın. |
| Kompoz kendi projeleriniz için kurulsun mu? | `e`, sonra **Enter** | Kompoz, kendi uygulamalarınızın onu bulacağı `~/.local` içine konur. |

İlk Kompoz uygulamanızı derleyip açtınız bile.

Bir şey ters giderse kurucu durur ve hangi adımın başarısız olduğunu söyler; nedenini onun üstündeki satırlar söyler (çoğu zaman eksik bir paket). Düzeltin ve aynı komutu yeniden çalıştırın: zaten orada olanı kullanır.

### Adım 3: kendi uygulamanızı oluşturun

İkinci betiği, uygulamanızın olmasını istediğiniz klasörden çalıştırın (ev klasörünüz olur):

```bash
~/kompoz/scripts/kompoz-new-tr.sh
```

Uygulamanızın adını (yalnızca **Enter**: `myapp`) ve klasörünü (yalnızca **Enter**: burada `myapp`) sorar. Klasörü üç dosyayla oluşturur, uygulamayı derler ve açmayı önerir: bir sayı ve bir **Add** düğmesi olan bir pencere. Her tıklama bir ekler.

Üç dosya:

- `main.cpp` uygulamanızın kendisidir. Jetpack Compose'lu Kotlin gibi yazılır: `Counter` bir ekran, `Text` yazı gösterir, `Button` bir düğmedir. `createApplication` uygulamanın başladığı yerdir.
- `CMakeLists.txt` tariftir: uygulamayı hangi dosyaların oluşturduğu ve Kompoz'u kullandığı.
- `.gitignore`, uygulamanızı git'te tutarsanız derlenen dosyaları git'in dışında bırakır.

### Adım 4: uygulamanızı değiştirin

`myapp/main.cpp`'yi herhangi bir metin düzenleyicide açın. `Text("Add")`'i `Text("Bir ekle")` yapıp dosyayı kaydedin. Sonra derleyip yeniden açın:

```bash
cd ~/myapp
cmake --build build && ./build/myapp
```

Düğme artık **Bir ekle** diyor. Hepsi bu kadar: `main.cpp`'yi değiştirin, derleyin, açın. [Eğitim](tutorial.md) sırada ne yazacağınızı adım adım gösterir. `.cpp` dosyalarınızdaki Kotlin'i anlayan bir düzenleyici için (VS Code, CLion, Android Studio, Kate) [Araçlar](tools.md)'a bakın.

### İki betiğin yaptıkları

Aynısı, elle; öğrenmek ya da kendiniz yapmak istediğinizde:

1. **Paketler:** bir derleyici, CMake ve [Gereksinimler](#gereksinimler)'deki kütüphaneler, sisteminizin paket yöneticisinden.
2. **Kompoz:** `git clone https://github.com/kasimtmc/kompoz.git ~/kompoz`
3. **Onu ve vitrini derlemek:**
   ```bash
   cmake -S ~/kompoz -B ~/kompoz/build -DCMAKE_BUILD_TYPE=Release -DKOMPOZ_BUILD_TESTS=OFF
   cmake --build ~/kompoz/build --target showcase -j 4
   ~/kompoz/build/showcase
   ```
4. **Kurmak:** `cmake --install ~/kompoz/build --prefix ~/.local`. Projeleriniz onu `find_package(kompoz)` ile bulur; kompozc `~/.local/bin` içine gider.
5. **Seçimleri hatırlamak:** Kompoz'un nereye kurulduğu ve hangi derleyicinin onu derlediği, `kompoz-new-tr.sh` için `~/.config/kompoz/setup.env` içinde. Bir uygulama, Kompoz'u derleyen derleyiciyle derlenir.
6. **Uygulamanız:** [Kompoz'u projenizde kullanmak](#kompozu-projenizde-kullanmak) bölümündeki `CMakeLists.txt` ve `main.cpp`; `cmake -S myapp -B myapp/build` ve `cmake --build myapp/build` ile derlenir.

## Gereksinimler

- Bir C++20 derleyicisi: GCC 13 ya da daha yenisi, veya Clang 17 ya da daha yenisi (Kompoz GCC 16 ve Clang 22 ile test ediliyor). GCC 13 bazı coroutine lambda'larında dahili derleyici hatasıyla çöküyor; GCC 14'te bu yok.
- CMake 3.24 ya da daha yenisi.
- Android ve web için derlemeyi yapan makinenin de bir C++ derleyicisi: Kompoz'un derleyicisi kompozc orada çalışır (bkz. [aşağısı](#kompozc)).
- FreeType ve libpng.
- İsteğe bağlı: metin şekillendirme için HarfBuzz (Arapça harf bağlama, Hint yazıları, bitişik harfler, emoji dizileri). Olmadan metin karakter karakter çizilir.
- Linux'ta isteğe bağlı: `AsyncImage`'ın resim indirmek ve WebP ile JPEG çözmek için kullandığı libcurl, libwebp ve libturbojpeg (3.0 ya da sonrası). libdbus, varsa, masaüstünün vurgu rengini ve açık ya da koyu tercihini okumak için çalışma anında yüklenir. Video oynatıcı için GStreamer (`gstreamer-1.0`, `gstreamer-app-1.0`, `gstreamer-video-1.0`; `libgstreamer1.0-dev` ve `libgstreamer-plugins-base1.0-dev`), oynattığını çözen eklentileriyle (`gst-plugins-good`, `gst-libav`).
- Linux'ta xkbcommon'ın başlıkları (`libxkbcommon-dev`; Arch'ta `libxkbcommon` ile gelir), bunlarla birlikte bir Wayland oturumunun üzerinde çalıştığı Kompoz'un kendi Wayland platformu için Wayland'inkiler (`libwayland-dev`; `wayland`), bir X11 oturumunun üzerinde çalıştığı X11 platformu için de X11'in, XInput 2'nin, Xcursor'ın ve XRandR'ın başlıkları (`libx11-dev`, `libxi-dev`, `libxcursor-dev`, `libxrandr-dev`; `libx11`, `libxi`, `libxcursor`, `libxrandr`); kitaplıkları çalışma anında yüklenir. İkisinden en az biri gerekir.
- Linux'ta GPU çiziminin Vulkan arka ucu için Vulkan'ın başlıkları (`libvulkan-dev`; Arch'ta ve Fedora'da `vulkan-headers`); Vulkan'ın kendisi çalışma anında yüklenir. Yoksa `scripts/fetch-deps.sh` onları indirir.

Linux'ta bunları dağıtımınızın paketlerinden kurun: `scripts/kompoz-install-tr.sh` (İngilizcesi `scripts/kompoz-install-en.sh`) hangi derleyiciyi, hedefleri ve seçenekleri istediğinizi sorar ve onları pacman, apt ya da dnf ile yapılandırılmış depolarınızdan kurar. Android, web ve Windows için Kompoz FreeType, HarfBuzz, zlib ve libpng'yi kaynaktan derler; `scripts/fetch-deps.sh` onları indirir (aşağıya bakın).

## Framework'ü ve vitrini derlemek

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/showcase
```

Bu; çekirdek kütüphaneyi (`kompoz_core`), uygulamaların üzerinde çalıştığı platform katmanını (`kompoz_app`), kompozc'yi (`.cpp` dosyalarınızdaki Kotlin kodunu C++'a çeviren derleyici), vitrin uygulamasını ve pencere açmadan çalışan testleri (`./build/kompoz_tests`, `./build/kompozable_tests`) derler.

İşe yarayan seçenekler:

| Seçenek | Varsayılan | Ne yapar |
|---|---|---|
| `KOMPOZ_BUILD_APP` | `ON` | Uygulamaların üzerinde çalıştığı platform katmanını (`kompoz::app`) derler. `OFF` yalnızca çekirdeği ve testleri, pencere sistemi olmadan derler. |
| `KOMPOZ_BUILD_EXAMPLES` | `ON` | Vitrini derler. |
| `KOMPOZ_BUILD_TESTS` | `ON` (Android, iOS ve web'de `OFF`) | Pencere açmadan çalışan testleri derler. |
| `KOMPOZ_VENDORED_DEPS` | Android, iOS, web ve Windows'ta `ON` | FreeType, HarfBuzz, zlib ve libpng'yi sistemdekileri kullanmak yerine `third_party/`'den derler. |
| `KOMPOZ_BUILD_COMPILER` | `ON` (çapraz derlemede `OFF`) | kompozc'yi Kompoz'la birlikte derler. Kapalıysa `kompozable` onu derlemeyi yapan makine için derler. |
| `KOMPOZC` | boş | Onun yerine kullanılacak sizin bir kompozc'niz (`compiler/`'dan derlenmiş ya da kurulmuş biri). |

lld bulunan masaüstlerinde, siz başka bir bağlayıcı seçmediyseniz Kompoz onunla bağlar: vitrin için GNU ld'nin yirmi beş saniyesi yerine yaklaşık bir saniye.

## Kompoz'u projenizde kullanmak

Kompoz'u bir alt dizin olarak (bir klon ya da git submodule) ekleyin, programın giriş noktasını getiren platform katmanına, `kompoz::app`'e bağlayın ve hedefinizi `kompozable`'a verin; böylece composable'ları Compose'un yazımıyla yazılabilir.

```cmake
cmake_minimum_required(VERSION 3.24)
project(myapp LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)

set(KOMPOZ_BUILD_EXAMPLES OFF)
set(KOMPOZ_BUILD_TESTS OFF)
add_subdirectory(kompoz)        # a clone or a git submodule

add_executable(myapp main.cpp)
target_link_libraries(myapp PRIVATE kompoz::app)
kompozable(myapp)           # kaynakları kompozc'den geçer: Kotlin yazımıyla @Kompozable işlevler
kompoz_copy_assets(myapp)       # fontlar ve lisanslar programın yanına
```

`kompozable`, Compose'un derleyici eklentisinin Kotlin'i yeniden yazdığı gibi, hedefin kaynaklarını C++ derleyicisinden önce kompozc'den geçirir: hedefin bütün kaynakları eklendikten sonra çağırın. `kompoz_copy_assets`, her uygulamanın birlikte dağıttığı şeyleri, yani gömülü Noto Sans fontlarını ve lisansları, her derlemede programınızın yanına kopyalar.

Ya da Kompoz'u bir kez kurup paket olarak bulun; Linux'ta, macOS'ta ya da Windows'ta. Sistemin FreeType,
HarfBuzz ve libpng'siyle derlendiyse onları yine orada bulur; kendi derlediğiyle derlendiyse (`scripts/fetch-deps.sh`: Windows ya
da `-DKOMPOZ_VENDORED_DEPS=ON`) onları yanına kurar:

```bash
cmake -S kompoz -B kompoz/build -DCMAKE_BUILD_TYPE=Release -DKOMPOZ_BUILD_EXAMPLES=OFF -DKOMPOZ_BUILD_TESTS=OFF
cmake --build kompoz/build -j
cmake --install kompoz/build --prefix ~/.local
```

```cmake
find_package(kompoz 0.1 REQUIRED)  # -DCMAKE_PREFIX_PATH=~/.local, orası zaten aranmıyorsa
add_executable(myapp main.cpp)
target_link_libraries(myapp PRIVATE kompoz::app)
kompozable(myapp)
kompoz_copy_assets(myapp)
```

Paket kompozc'yi de kaynaklarıyla birlikte kurar; başka bir makine için derlenen bir uygulama için.

vcpkg ya da Conan ile, deponun bir klonundan (overlay port'u ve reçetesi o klonu, paket yöneticisinin FreeType,
HarfBuzz ve libpng'siyle derler), ardından yukarıdaki gibi `find_package(kompoz)`:

```bash
vcpkg install kompoz --overlay-ports=kompoz/packaging/vcpkg/ports
conan create kompoz/packaging/conan --build=missing -s compiler.cppstd=20
```

Linux'ta ve macOS'ta `AsyncImage` JPEG'i libjpeg-turbo ile (2.x ya da 3.x), WebP'yi libwebp ile çözer ve libcurl ile
indirir (Windows, Android ve web kendilerininkini kullanır). Her biri bulunursa kullanılır; `-DKOMPOZ_WITH_JPEG=ON` (ya
da `WEBP`, `CURL`) onu zorunlu kılar, `OFF` dışarıda bırakır. vcpkg'nin `jpeg`, `webp`, `curl` özellikleri ve Conan'ın
`with_jpeg`, `with_webp`, `with_curl` seçenekleri (hepsi varsayılan olarak açık) aynı şeydir.

`main.cpp`'nizde Kotlin yazımıyla composable'larınız bulunur ve `main` yerine `kompoz::createApplication`'ı tanımlar:

```kotlin
@Kompozable
fun Counter() {
    var count by remember { mutableStateOf(0) }

    Column(modifier = Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        Text("Sayı: $count", style = MaterialTheme.typography.titleLarge)
        Button(onClick = { count++ }) { Text("Ekle") }
    }
}

kompoz::Application kompoz::createApplication(int, char**) {
    return {.title = "Demo", .content = [] { MaterialTheme(lightColorScheme(), [] { Counter(); }); }};
}
```

Kompoz'un tamamı tek bir başlık dosyasında, `#include <kompoz/kompoz.hpp>`, ve `kompoz` isim alanındadır; composable'ları olan bir dosya, bir Kotlin dosyasının Compose'un paketlerini içe aktardığı gibi, ondan sonra `using namespace kompoz;` der. [Compose'dan geliyorsanız](coming-from-compose.md), kompozc'nin neyi okuduğunu ve çevresindeki C++ ile nasıl buluştuğunu gösterir.

### kompozc

kompozc derlemeyi yapan makinede çalışır. Kompoz o makine için derlenirken onu kendisiyle birlikte derler; başka biri için derlenirken (Android, web) `kompozable` onu ilk gerektiğinde `compiler/`'dan, bu makinenin C++ derleyicisiyle kendi başına derler. Öyle bir derleyicinin olmadığı yerde (Visual Studio'nunki olmadan Windows'ta Android Studio), `KOMPOZC`'yi başka yerde Kompoz'un `compiler/`'ından derlenmiş (`cmake -S kompoz/compiler -B build-kompozc && cmake --build build-kompozc`) ya da Kompoz'la kurulmuş bir kompozc'ye ayarlayın.

### Application

`createApplication` komut satırını alır ve bir `Application` döndürür:

| Alan | Anlamı |
|---|---|
| `title` | Pencerenin başlığı. |
| `width`, `height` | Masaüstünde pencerenin dp cinsinden ilk boyutu. |
| `content` | Pencereyi dolduran composable. |
| `fontPath`, `boldFontPath`, `mediumFontPath` | Gömülü fontlar yerine kullanılacak fontlar. |
| `imageDiskCacheBytes` | `AsyncImage`'ın indirdiği resimlerin ne kadarının diskte tutulacağı (varsayılan 64 MB; 0 hiçbirini tutmaz). |
| `gpuPriority` | İki GPU'lu bir bilgisayarda hangisinin çizeceği, Compose Desktop'un Skiko'sundaki gibi, masaüstünde: `GpuPriority::Auto` (varsayılan) Linux'un söyleyebildiği yerde ekranın bağlı olduğu GPU, yoksa tümleşik olan; `Integrated` tümleşik olan; `Discrete` harici olan, yoksa tümleşik olan. Linux'ta `Discrete` değilse, ekranın bağlı olmadığı bir NVIDIA GPU'sunun (dizüstündeki Optimus GPU'su) Vulkan sürücüsü yüklenmez: yüklenirse o GPU'yu uygulama açılırken ve kapanırken uykusundan uyandırır, her birinde 2 sn kadar. `KOMPOZ_GPU_PRIORITY` bunu geçersiz kılar ([Araçlar](tools.md) sayfasına bakın). |

Masaüstünde komut satırı, uygulamanın açılışta açacağı bir derin bağlantı taşıyabilir, örneğin `./myapp kompoz://item/42` ([Gezinme](navigation.md) sayfasına bakın).

### Başka pencereler

Masaüstünde bir uygulama, Compose Desktop'taki gibi başka pencereler açar: `Window` oluşturulduğu sürece bir pencere açar, kompozisyondan çıkınca da kapatır. İçeriği, uygulamanın durumunu ve `Window`'un çağrıldığı yerin kompozisyon yerellerini (temayı) gören kendi kompozisyonudur; kullanıcının onu kapatması `onCloseRequest`'i çağırır, karar onundur (çoğunlukla onu artık oluşturmayarak).

```kotlin
@Kompozable
fun Phones(apps: List<String>) {
    var shown by remember { mutableStateOf(true) }
    val state = rememberWindowState(size = DpSize(400.dp, 860.dp))
    Button(onClick = { state.toFront() }) { Text("Öne getir") }
    if (shown) {
        Window(onCloseRequest = { shown = false }, title = "Mesajlar", state = state) {
            Text("${apps.size} uygulama")
        }
    }
}
```

`WindowState` pencerenin boyutunu (dp), küçültülmüş olup olmadığını ve yerleşimini (`placement`: `WindowPlacement.Floating`, `Maximized` ya da `Fullscreen`; `rememberWindowState(placement = …)`) tutar; hepsi koddan ayarlanır (pencere ona uyar) ve kullanıcı değiştirdikçe geri okunur (Linux'ta, Windows'ta ve macOS'ta: tam ekran Windows'ta, Compose Desktop'unki gibi, çerçevesiz pencerenin monitörünü kaplamasıdır; macOS'ta kendi alanıdır). `toFront()` pencereyi geri getirip klavye odağıyla öne çıkarır. `visible = false` onu oluşturulmuş ama gösterilmemiş tutar. Uygulamanın penceresini kapatmak hepsini kapatır. Bir uygulamaya tek pencere veren Android'de ve web'de bir `Window` gösterilmez. Bir betik birine başlığıyla ulaşır: `@Mesajlar: shot mesajlar.png` ([Araçlar](tools.md) sayfasına bakın).

## Platformlar

### Linux

Yukarıdaki derleme yeterlidir. Koyu mod ve masaüstünün vurgu rengi XDG masaüstü portalından gelir ve değiştikçe onu izler: `isSystemInDarkTheme()` ve `dynamicLightColorScheme()` bunları görür. `wallpaperLightColorScheme()` için duvar kağıdı masaüstünün ayarlarından okunur (KDE Plasma, GNOME, Cinnamon, MATE, Xfce). Bir Wayland oturumunda pencerenin çerçevesini, çizdiği yerde (KDE Plasma, Sway) bileşikleyici çizer; çizmediği yerde (GNOME) başlık çubuğunu sistemin renkleriyle ve masaüstünün dizdiği düğmelerle Kompoz kendisi çizer, pencerenin çevresine de onu boyutlandıran gölgeler koyar.

### Windows

Windows derlemeleri Linux'tan MinGW-w64 ile çapraz derlenir (Arch'ta: `pacman -S mingw-w64-gcc`). Bağımlılıklar kaynaktan derlenip statik bağlanır; böylece program yalnızca Windows'un kendi DLL'lerine ihtiyaç duyar ve Windows 10 ve sonrasında Kompoz'un kendi Win32 platformunda çalışır: her monitörün DPI'ını bilir, başlık çubuğu Windows'un koyu moduyla koyulaşır.

```bash
scripts/fetch-deps.sh
cmake -S . -B build-windows -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64-x86_64.cmake -DCMAKE_BUILD_TYPE=Release
cmake --build build-windows -j
```

Çalıştırılabilir dosyayı yanında `fonts/` ve `licenses/` klasörleriyle dağıtın. Testler Wine altında da çalışır: `WINEPATH=/usr/x86_64-w64-mingw32/bin wine build-windows/kompoz_tests.exe`.

Kompoz'un OpenGL ES üzerindeki GPU renderer'ı (`KOMPOZ_GPU=gles`), uygulamanın yanında ANGLE'ın `libEGL.dll` ve `libGLESv2.dll` dosyaları varsa ANGLE'ı kullanır: Direct3D 11 üzerinde OpenGL ES, her Windows GPU'sunda aynı. vcpkg onları Google'ın kaynağından derler (`vcpkg install angle:x64-windows-release`: `bin/` klasöründeki DLL'leri dağıtın, kullandıkları `zlib1.dll` de onların arasındadır); onlar yoksa GPU sürücüsünün kendi OpenGL ES'i kullanılır. Vulkan sürücüsü olmayan bir Windows bilgisayarında (bir sanal makine, Uzak Masaüstü, bir CI makinesi) bunların hiçbiri yoktur: uygulamayla ANGLE'ı da dağıtın; orada Direct3D 11'in WARP'ıyla işlemcide çizer.

### Android

Android SDK, NDK 29.0.14206865, SDK'nın CMake 4.1.2'si (Android Studio'nun SDK Manager'ından ya da `sdkmanager "ndk;29.0.14206865" "cmake;4.1.2"` ile) ve JDK 17 ya da daha yenisi gerekir (Android Studio'yla gelen JBR iş görür).

```bash
scripts/fetch-deps.sh
cd examples/showcase/android && ./gradlew installDebug
```

`fetch-deps.sh`, FreeType, HarfBuzz, zlib ve libpng'yi sabitlenmiş sürümlerde `third_party/`'ye indirir ve SHA-256 özetlerini doğrular. Gradle, Kompoz'un CMake projesini NDK ile uygulamanızın `libmain.so`'suna derler; yol üstünde de bilgisayarınız için kompozc'yi (bkz. [kompozc](#kompozc)).

Kendi uygulamanızı yapmak için vitrinin `android/` klasöründen başlayın: içinde yalnızca manifest, bir tema ve Kompoz'un `KompozActivity`'sini genişleten bir `MainActivity` var (`KompozActivity` `libmain.so`'yu yükler, uygulamanızı kendi UI iş parçacığında çalıştırır ve her kareyi ekranın ritminde çizer). Manifest ayrıca Kompoz'un `dev.kompoz.KompozFiles` etkinliğini bildirir; dosya diyalogları ondan gösterilir ([Dosyalar](resources.md#dosyalar)). Fontlar APK'ya Kompoz'un `assets/` klasöründen girer. `build.gradle.kts`'i video oynatıcının motorunu da ekler (`platform/android/java-media3` ve Media3'ün kütüphaneleri; manifestteki `WAKE_LOCK` ve `supportsPictureInPicture` onunla gelir): videosuz bir uygulama bunları dışarıda bırakır ([Video](material.md#video)). Android'de Kompoz; önerili yazılım klavyesini, kenardan kenara (edge-to-edge) kenar boşluklarını, geri hareketini ve tahmine dayalı geriyi, sistemin koyu modunu ve yazı boyutunu, Android 12+'da dinamik rengi ve TalkBack'i destekler. Android etkinliği hâlâ çalışan bir süreçte yeniden oluşturduğunda (son uygulamalardan kaydırılıp kapatıldığında bir ön plan servisi süreci tuttuysa), uygulama onda yeniden başlar; Compose'un yeni bir etkinlikteki `setContent`'i gibi: kompozisyonu yenidir, sürecin tuttukları (statikler, tekil nesneler, servislerinin yürüttükleri) kalır.

### Web

Kompoz tarayıcı için Emscripten ile derlenir (Arch'ta: `pacman -S emscripten`). FreeType, HarfBuzz, zlib ve libpng kaynaktan derlenir; fontlar ve resimler sayfanın yanındaki bir `.data` dosyasına paketlenir. Uygulama Kompoz'un kendi web platformunda çalışır: yazma ve giriş yöntemleri (ve telefonun klavyesi) gizli bir metin alanından geçer, pano sistemin panosudur (Ctrl+C ile kopyalanır, Ctrl+V ile yapıştırılır), sayfaya dosya ve metin bırakılabilir, `keepScreenOn` ekranı uyanık tutar (Wake Lock).

```bash
scripts/fetch-deps.sh
emcmake cmake -S . -B build-web -DCMAKE_BUILD_TYPE=Release -DKOMPOZ_BUILD_TESTS=OFF
cmake --build build-web -j
python3 -m http.server 8765 --directory build-web
```

Ardından `http://localhost:8765/showcase.html` adresini açın. Web'de thread yoktur; bu yüzden bir thread'e koyacağınız iş onun yerine bir coroutine'de çalışır. Gömülü fontta olmayan karakterler (emoji, CJK, Arapça) tarayıcının kendi fontlarıyla çizilir. Sayfanın sorgusu uygulamanın ortamıdır (`showcase.html?KOMPOZ_GPU=gles`, bkz. [Araçlar](tools.md#ortam-değişkenleri)): Kompoz'un GPU renderer'ı orada WebGL 2 (`gles`) ya da WebGPU (`webgpu`) üzerinde çizer. Sayfa ASYNCIFY ile bağlanır; bir okuma (içine çizilen bir bitmap, bir ekran görüntüsü) WebGPU'yu onunla bekler.

Kendi uygulamanızın web derlemesi için Emscripten seçeneklerini `examples/showcase/CMakeLists.txt`'den kopyalayın.

### macOS ve iOS

macOS'ta Kompoz, Linux'taki gibi Homebrew'un FreeType, HarfBuzz ve libpng'siyle derlenir (`brew install freetype harfbuzz libpng`) ve çalışır: CI onu orada derliyor, testleri ve bir uygulamayı gerçek bir pencerede, Kompoz'un kendi macOS platformunda (AppKit, Metal) çalıştırıyor. Henüz bir Mac'te elle kullanılmadı, oradaki ekran okuyuculara da (NSAccessibility) bağlı değil. iOS derlenmedi: Android'inki gibi bir Xcode projesi ya da CMake kurulumu gerekiyor.

## Masaüstünde sistem tepsisi

`Tray` kompozisyonda kaldığı sürece bir simge gösterir. `ImageBitmap`, ipucu metni, etkinleştirme işlevi ve `Item` ile `Separator` içeren bir `MenuScope` alır. Durum değiştiğinde simge ve menü güncellenir. Masaüstü uygulamasının `onCloseRequest` işlevi pencereyi gizlerken kompozisyon ve efektler çalışmayı sürdürebilir:

```kotlin
@Kompozable
fun App() {
    val icon = imageResource("tray.png")
    Tray(icon = icon, tooltip = "Uygulamam", onAction = { setAppWindowVisible(true) }) {
        Item("Aç", onClick = { setAppWindowVisible(true) })
        Separator()
        Item("Çık", onClick = { exitApplication() })
    }
}

kompoz::Application kompoz::createApplication(int, char**) {
    return {.title = "Uygulamam", .content = [] { App(); }, .onCloseRequest = [] {
        if (kompoz::isTraySupported()) kompoz::setAppWindowVisible(false);
        else kompoz::exitApplication();
    }};
}
```

Windows bildirim alanını, Linux ise StatusNotifierItem sunucusunu kullanır (örneğin KDE Plasma veya GNOME AppIndicator eklentisi). Tepsi bulunmadığında `isTraySupported()` ile kapatma düğmesi uygulamadan çıkabilir. Tepsi API'si telefonda arka plan servisi oluşturmaz; Android uygulaması bunu servis yaşam döngüsüyle yönetir.

### Bildirimler

Compose Desktop'taki gibi bildirim bir tepsi simgesinin durumuyla gönderilir: `rememberTrayState()`, `Tray`'e `state` olarak verilir ve `sendNotification` çağrılır:

```kotlin
@Kompozable
fun Notifier(icon: ImageBitmap) {
    val trayState = rememberTrayState()
    Tray(icon = icon, state = trayState, tooltip = "Uygulamam")
    Button(onClick = { trayState.sendNotification(Notification("Uygulamam", "3 dosya alındı", Notification.Type.Info)) }) {
        Text("Bildir")
    }
}
```

`Notification.Type`, `None`, `Info`, `Warning` ya da `Error` olur: bildirimin gösterildiği simge (`None` ile tepsi simgesininki). Linux'ta masaüstünün bildirimidir (`org.freedesktop.Notifications`: KDE'ninki, GNOME'unki, mako, dunst), simgeyi gösteren bir tepsi olmasa da; Windows'ta bildirim alanındaki simgenin bildirimi (Windows 10'dan itibaren bir bildirim kartı). Başka yerde gösterilmez. `Tray`'i oluşturulmadan gönderilen bildirim onu bekler.

### Tepsi simgesinde panel

`onAction`, simgeye tıklanan noktayı da alabilir (`{ at -> … }`, ekran koordinatlarında bir `IntOffset?`; sunucu bildirmezse `null`). `popup = WindowPopup(anchor = at)` verilen bir `Window`, panellerin kendi uygulamacıkları gibi orada simgenin paneli olarak açılır: başlık çubuğu yoktur, diğer pencerelerin üstünde ve panelin yanında durur; klavye odağını kaybettiğinde (başka yere tıklanınca) ya da içeriği Escape'i kullanmadığında `onCloseRequest` çağrılır:

```kotlin
@Kompozable
fun TrayPanel(icon: ImageBitmap) {
    var popup by remember { mutableStateOf<WindowPopup?>(null) }
    Tray(icon = icon, tooltip = "Uygulamam", onAction = { at -> popup = WindowPopup(anchor = at) })
    popup?.let { p ->
        Window(onCloseRequest = { popup = null }, popup = p,
               state = rememberWindowState(size = DpSize(380.dp, 560.dp))) {
            Text("panel")
        }
    }
}
```

Wayland'de panel bir wlr-layer-shell yüzeyidir (KDE Plasma, Sway, Hyprland) ve noktanın bulunduğu ekranın yakın kenarına yerleşir; bileşicide layer-shell yoksa (GNOME) sıradan bir penceredir. X11'de çerçevesiz, hep üstte duran ve görev çubuğunda görünmeyen bir pencere, Windows'ta ise bir `WS_POPUP` araç penceresidir; ikisi de çalışma alanı içinde noktaya yerleşir. Diğer platformlarda normal bir penceredir. Panel bilgisi pencere açılırken bir kez okunur.

`WindowPopup`'ın iki alanı panelin davranışını değiştirir. `dismissOnFocusLoss = false` (Compose'un `PopupProperties`'indeki `dismissOnClickOutside` gibi), klavye odağı başka bir pencereye geçtiğinde paneli açık tutar; böylece tıklaması odağı alan bir dosya yöneticisinden panele dosya sürüklenebilir. İçeriğin kullanmadığı Escape onu yine kapatır, onun dışında uygulama kapatır (simgesine yeniden tıklanınca). `focusOnHover = true`, yalnızca tıklanınca değil işaretçi üzerine gelince de klavyeyi panele verir; böylece kısayolları tıklamadan çalışır (`Modifier.onKeyEvent`'in yakaladığı Ctrl+V). Wayland'de layer yüzeyi, işaretçi üzerindeyken klavyeyi tek başına alır, işaretçi çıkınca yeniden yalnızca istendiğinde alır; X11'de işaretçi girince giriş odağı ona verilir; Windows'ta ön plandaki pencere olur; macOS'ta anahtar pencere olur ve uygulama etkinleşir. Wayland'de sıradan bir pencere (layer-shell yoksa) odağı bu yolla alamaz: bileşici onu pencere tıklanınca verir.

```kotlin
@Kompozable
fun DropPanel(icon: ImageBitmap) {
    var popup by remember { mutableStateOf<WindowPopup?>(null) }
    Tray(icon = icon, tooltip = "Uygulamam", onAction = { at ->
        popup = if (popup == null) WindowPopup(anchor = at, dismissOnFocusLoss = false, focusOnHover = true) else null
    })
    popup?.let { p ->
        Window(onCloseRequest = { popup = null }, popup = p) {
            Text("dosyaları buraya bırakın")
        }
    }
}
```

`transparent = true` verilen bir `Window` (Compose Desktop'taki gibi), içeriğinin hiçbir şey çizmediği her yerde saydamdır. Böylece kendi şekli olan bir içerik, çevresinde masaüstünü gösterir: yuvarlak köşeli bir panel gibi. Saydam bir pencere, açılır pencere gibi çerçevesizdir (yalnızca `undecorated = true` da verilebilir: çerçeve ve başlık çubuğu olmaz, pencerenin tamamını içerik çizer):

```kotlin
@Kompozable
fun RoundedPanel(onClose: () -> Unit) {
    Window(onCloseRequest = onClose, popup = WindowPopup(), transparent = true) {
        Surface(shape = RoundedCornerShape(16.dp), tonalElevation = 2.dp) {
            Text("panel", modifier = Modifier.padding(24.dp))
        }
    }
}
```

Wayland'de pencerenin yüzeyi bir alfa kanalı taşır. X11'de bir bileşik pencere yöneticisi çalışıyorsa 32 bitlik bir görsel alır. macOS'ta şeffaf arka planlı, opak olmayan bir penceredir. Windows'ta takas zincirinin alfası, GPU'nunki izin verdiği yerde birleştirilir (Vulkan takas zincirleri genellikle izin vermez); Windows 11 pencerenin köşelerini her durumda yuvarlar. Bunların hiçbiri mümkün değilse pencere eskisi gibi opaktır. Uygulamanın kendi penceresi için `Application`'da da `transparent` ve `undecorated` vardır.

## Paketleme

```bash
scripts/package.sh
```

`package.sh`, vitrini araç zincirini bulduğu her platform için `dist/` içine paketler: bir Linux `.tar.gz`'si, bir Windows `.zip`'i, hata ayıklama anahtarıyla imzalanmış bir Android `.apk`'sı ve bir web `.zip`'i. Yalnızca bazılarını derlemek için platformları adlarıyla verin: `scripts/package.sh linux web`. Paketler `CMakeLists.txt`'deki sürümü taşır; sürümün etiketinden derlenmediklerinde ayrıca commit'i de. Kendi uygulamanızı paketlerken betiği örnek alın.

## Ayrıca bakın

- [Eğitim](tutorial.md): ilk uygulamanız, adım adım.
- [Araçlar](tools.md): kaydedince yeniden derleme, önizlemeler, ekran görüntüleri ve profil çıkarma.
