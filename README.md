# MultiRoblox | Youd

Small native Win32 launcher/status window based on the supplied Multiple_ROBLOX sources. It creates the two Roblox singleton named mutexes used by that reference to enable multiple client instances. It does not terminate any Roblox process. Launch each account through Roblox in a browser; Roblox may still prevent simultaneous sessions for the same account.

## Build

Run `build.bat` from this folder or double-click it. Visual Studio C++ Build Tools (MSVC and Windows SDK) are required. Output: `build\MultiRoblox.exe`.

Keep `Youd.ico` next to the executable: the icon is embedded for the Windows app icon, and its animated frames are read from this file at runtime. The static center image uses the first frame.

## Layout

- `src\main.cpp` — window, gradient UI, animated icon rendering, mutex setup
- `src\app.rc` — embedded application icon
- `src\resource.h` — resource identifiers
- `build.bat` — MSVC build script
