# Splatviewer UE — qualification lab

Target: Unreal Engine 5.9 Preview, Windows x64, DX12 SM6, OpenXR.
This is the sole active viewer target; the historical Unity project is retained unchanged. No third-party code or binaries are redistributed here.

## Qualification order
1. guwinston/UEGaussianSplatting: current reference renderer and direct external PLY path.
2. Epic Gaussian Splat Asset: audit the actual installed UE5.9 plugin; editor import alone is not runtime loading.
3. YuanBaoSMadLab/OpenSplat4D: hierarchical LOD and 4D; compare against NanoGS.
4. External MLSLabs and XGRIDS only if compatible binaries and usage terms are available.
5. UEPointForge: no code reuse until license is established.

Run the environment audit from PowerShell:
```powershell
& ./tools/unreal/Audit.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.9'
```
Record exact engine changelist, compiler, driver and candidate commit before compiling. This lab has experimental viewer and XR code, but no packaged UE5.9 or headset qualification. See Qualification.md for the local native renderer inventory command.

Acceptance: packaged external PLY loading, both eyes, deterministic idle rendering, SH0/SH3 fidelity, metric scale, unload/reload, frame-time and memory comparison with Unity. No renderer selected until measured.
