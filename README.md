# StuntGP: Vulkan / Metal Port
StuntGP Ported on MacOS (ARM64) and Linux (x86, ARM) using Metal Graphics API, and Vulkan Graphics API. 

>[!NOTE]
>This was build and tested on linux **Debian 13** with KDE Desktop Enviroment and MacBook Air M5 with MacOS 27.2.

>[!NOTE]
>AI has been used for porting the game to Vulkan and Metal, Code was still checked manually by me, the logos for the RPC and the game were hand drawn by me.

>[!WARNING]
>VULKAN 1.3 AND ABOVE IS REQUIRED FOR LINUX BUILD, ARM PROCESSOR (M1 and above) IS REQUIRED FOR MACOS PORT.

>[!WARNING]
>MOST OF THE CODE AND DOCUMENTATION ARE IN ITALIAN I WILL FIX IT LATER SORRY!

# Special Thanks to:
Dreiji: Original porter for the DirectX12 Port\
The community on the [Trickstart](https://discord.gg/ykzAWnA) Discord Server

# Building the game:
in the tools/porting directory, there are several scripts for building the game for diffrent platforms, keep in mind that windows isn't still supported.

>[!WARNING]
>To build the game you will need the StuntGP data/retail folder, which isn't included in the repo, you need to place it in the root directory of the cloned repo.
>Example: StuntGP-VMP/data/retail.

>[!NOTE]
>CMake and ninja are needed for compiling the project.

## BUILDING FOR MACOS:
>[!NOTE]
>XCode is needed to build for macOS, for iOS you will need the separate iOS development package in XCode.

For iOS and macOS build, you MUST build on macOS, use the macOS script: "make_macos_app.sh" to build the app file for macOS, then use the build_ios.sh to build for iOS, you must build the macOS .app file first and then run build_ios.sh to build it for iOS, or the script WILL fail.

## BUILDING FOR LINUX and ANDROID.
Linux and android can be built from mostly everywhere as long as you have Android Studio installed, with android sdk build-tools, platform-tools and the android 16 sdk platform downloaded, you need CMake and Ninja and basedevel packages installed on linux too.

To build for Android use the: build-android.sh script
To build for Linux use the: make-linux-package.sh --> On macOS you will need a docker setup in order to build it.

# Known Issues:
1. Building on Windows
2. Multiplayer

# FAQ:
### What happend to StuntGP-Unix?
> StuntGP-Unix has been archived as a repository and will not be manteined by me. this method is much easier.
