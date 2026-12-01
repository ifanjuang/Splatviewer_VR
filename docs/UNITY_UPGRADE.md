# Unity upgrade target

Target editor: **6000.6.11f1**, released 2026-11-26, https://unity.com/releases/editor/archive . Use the same editor for Windows and Android. Unity 6.7 LTS is not assumed released.

Baseline: Windows 6000.3.11f1 / URP 17.3.0 / OpenXR 1.16.1 / Input 1.19.0 / XR Management 4.5.4. Android 6000.0.69f1 / URP 17.0.4 / OpenXR 1.13.1 / Input 1.11.2 / XR Management 4.5.0.

Migration procedure:
1. Install target editor via Hub with Android Build Support, SDK/NDK/OpenJDK and Windows IL2CPP support as needed.
2. Use a separate migration branch. Open both projects in target editor, run Project Auditor and API updater, resolve editor-compatible released URP, OpenXR, Input System, XR Management, Burst and Collections through Package Manager. Do not invent package versions or editor revision hashes. Retain local package reference.
3. Audit serialized scene, OpenXR feature settings, input bindings, graphics APIs, URP assets and renderer feature changes. In particular validate RenderGraph custom pass and stereo projection. Do not enable SPI or foveation until renderer supports them.
4. Commit editor-generated ProjectVersion, manifest, lockfiles and necessary asset changes together. Exclude Library, Temp, logs and build products. Keep platform-specific graphics settings.
5. Compile and run regression fixtures, desktop, PCVR and Android IL2CPP builds. Verify Quest tracking, browser, grabs, recentering and playback. Compare Aras-p and Ninjamode on this same editor.

Status: target selected, migration not yet executed in Unity. Existing version files and lockfiles deliberately unchanged until editor migration. UE5 and main unaffected.
