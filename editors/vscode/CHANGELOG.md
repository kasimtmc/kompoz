# Changes

## 0.3.1

- kompozc not found is said in a notification, with the way to the setting, and nothing is started (it said only that
  `kompozc --lsp` didn't start); the next file with Kotlin code opened, after kompozc is built, looks again. One
  set in the settings or in `KOMPOZC` that isn't there is said so, not started.
- kompozc built in the project is found in more places: `build-*/` and `out/` as well, one or two directories down in
  them (CMake presets' `build/<preset>`, `out/build/<preset>`), and Kompoz's own in a project that takes Kompoz with
  FetchContent (`_deps/kompoz-build/compiler/kompozc`).
- kompozc on `PATH` is looked for before it is started, so that none there is said as above.

## 0.3.0

- Its version is the plugin for CLion and Android Studio's (from 0.1.1 to 0.3.0 for that): the two are released
  together, from one tag.

## 0.1.1

- Kompoz's icon.

## 0.1.0

- C++ sources with Kotlin declarations (`@Kompozable`, `fun`, `val`, `data class`, ...) shown as Kompoz C++: the
  Kotlin highlighted as Kotlin (a grammar of its own, and kompozc's semantic tokens), the C++ as C++; the C/C++ and
  clangd extensions leave such files alone. Plain C++ stays C++.
- `kompozc --lsp` started for them, found in the `kompoz.kompozcPath` setting, `KOMPOZC`, a build in the workspace or
  on `PATH`; `kompoz.clangdPath` and `kompoz.clangdArguments` for the clangd behind it; a command to restart it.
