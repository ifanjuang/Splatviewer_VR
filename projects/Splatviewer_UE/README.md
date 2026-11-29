# Splatviewer UE — qualification lab

Target: Unreal Engine 5.9 Preview, Windows x64, DX12 SM6, OpenXR.
This directory is isolated from the existing Unity project. No third-party code or binaries are redistributed here.

## Qualification order
1. guwinston/UEGaussianSplatting: static GPU renderer.
2. YuanBaoSMadLab/OpenSplat4D: hierarchical LOD and 4D; compare against NanoGS.
3. External MLSLabs and XGRIDS only if compatible binaries and usage terms are available.
4. UEPointForge: no code reuse until license is established.

Run the environment audit from PowerShell:
```powershell
& ./tools/unreal/Audit.ps1 -EngineRoot 'C:\Program Files\Epic Games\UE_5.9'
```
Record exact engine changelist, compiler, driver and candidate commit before compiling. This is a qualification scaffold, not yet a playable Unreal project.

Acceptance: packaged external PLY loading, both eyes, deterministic idle rendering, SH0/SH3 fidelity, metric scale, unload/reload, frame-time and memory comparison with Unity. No renderer selected until measured.
