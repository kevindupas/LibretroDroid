# LibretroDroid (NewGBA fork)

Fork of [Swordfish90/LibretroDroid](https://github.com/Swordfish90/LibretroDroid), used as the emulation frontend of NewGBA.
Development happens on the **`newgba`** branch, based on upstream release `0.14.0`.

### Changes compared to upstream
* **Real-time clock persisted with the SaveRAM.** `serializeSRAM()` returns the SRAM followed by the core's
  `RETRO_MEMORY_RTC` data when the cartridge has a clock (e.g. MBC3: Pokémon Gold/Silver/Crystal), and
  `unserializeSRAM()` restores both. Same layout as mGBA's `.sav` files; saves without the RTC suffix still load.
* **Builds with current tooling:** Android Gradle Plugin 9, Gradle 9, Kotlin DSL, NDK 27 (missing `<functional>` includes fixed).
* Only `arm64-v8a` is built by default; pass `-Plibretrodroid.abis=arm64-v8a,armeabi-v7a,x86_64` for more ABIs.
* The sample app is not part of the build on this branch yet.

### Using it as a Gradle module
```kotlin
// settings.gradle.kts of the including project, with this repo as a git submodule in ./libretrodroid
include(":libretrodroid")
project(":libretrodroid").projectDir = file("libretrodroid/libretrodroid")
```
Requires NDK `27.1.12297006` and CMake `3.22.1`.

### Keeping up with upstream
```bash
git remote add upstream https://github.com/Swordfish90/LibretroDroid.git
git fetch upstream --tags
git merge <upstream tag>
```

---

## Upstream README
LibretroDroid is a simple C++ LibRetro frontend library for Android. It's powering [Lemuroid](https://github.com/Swordfish90/Lemuroid).

### Supported features:
* 2D Cores
* GL Cores
* Audio
* Gamepad events
* Serialization and Deserialization of game states
* Serialization and Deserialization of SaveRAM
* Simple shader effects (CRT and LCD)
* Touchscreen
* Multiple disk support
* Core variables

### Tested working cores:
* Stella
* Gambatte
* mGBA
* Mupen64Plus
* Snes9x
* QuickNES
* fceumm
* nestopia
* PPSSPP
* fbneo
* picodrive
* Genesis Plus GX
* DeSmuME
* PCSXReARMed

### Setup
LibretroDroid can be added to a standard build.gradle file.
```
[app/build.gradle]
dependencies {
    ...
    implementation 'com.github.swordfish90:libretrodroid:<version>'
    ...
}
```
