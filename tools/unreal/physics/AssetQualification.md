# Offline asset qualification (experimental)

Run from this directory in a separate Python environment with the existing sphysics package, NumPy, Pillow, PyTorch CUDA, gsplat 1.5.3, and optionally plyfile. Do not modify the ComfyUI environment. Reuses the existing gsplat N-D feature rasterization API (https://docs.gsplat.studio/versions/1.5.3/apis/rasterization.html), Sapiens proxy, calibration and surface-bridge modules.

Copy qualification.example.json into the asset directory and customize it. Supply the actual source image (already orientation-normalized), camera-local GS geometry, and the matching physics_proxy.npz/.json, geometry_alignment.npz/.json and surface_mesh.npz/surface_mesh_meta.json. Paths resolve relative to the manifest; absolute paths also work. Fill each SHA-256 using e.g. PowerShell Get-FileHash -Algorithm SHA256 <path> and lowercase the hexadecimal hashes. Declare the shared image SHA-256 explicitly only after checking that all producers used that source. This is a caller attestation, not automatic proof of common image identity. Input files are hashed before and after the run. Inputs must remain immutable. The sample clipping, moment window, camera convention and thresholds are illustrative, not universal presets. Verify the source pixel convention rather than inferring it from image dimensions.

For geometry_kind=native_npz, provide means[N,3], quats[N,4] WXYZ, scales[N,3] linear, opacities[N] linear, K[3,3] and source_hw[H,W], in source order. The PLY mode uses the existing gs_input adapter and requires valid camera metadata or explicit camera_K. This command consumes prepared assets; it does not run Sapiens/Sharp inference or implement a new native exporter.

Command:

    python qualify_asset.py Q:\path\qualification.json Q:\path\diagnostics_run_01

The output directory must not already exist. Exit 0 means the calibration fit was accepted, NOT that the runtime is ready or all GS are bound. Exit 2 means the fit was rejected. Other errors fail without a completed report. Treat report.json as the completion marker.

- depth_diagnostics.npz: source-depth mean, center spread, thickness and combined spread, opacity, valid mask, outside-window fraction, locked target depth, calibration confidence and semantic group.
- binding_diagnostics.npz (only if calibration accepted): source-order uint8 status code, final admission mask, face IDs (-1 unbound), barycentric weights and confidence. The status describes the association candidate; admission describes the subsequent surface binding gate. Neither represents a runtime buffer.
- binding_preview.png: nearest projected center per raster pixel, green admitted, amber shell, red rejected, black no center. Not a real splat rendering or a coverage measurement; all source-order counts are in the report.
- report.json: fit status, calibration residuals, settings, input/output SHA-256, full source intrinsics in integer-center convention, source/raster dimensions, candidate counts and admitted binding count.

Calibration uses the existing Sapiens sparse raster without filling holes. Both cameras are mapped to its grid with endpoint scaling; the observed points must reproject sufficiently close to their grid coordinates. The metric lock is applied once to observed depth. Semantic body groups (not MHR compartment IDs) gate the fit; shell/background classes are excluded. Calibration reprojection limits are in raster pixels; correspondence limits are in original source pixels. The moment window is independent of clipping; the command rejects positive-Z, nonzero-opacity centers outside the clipping interval. This is only a center-based check and does not guarantee that all Gaussian tails or hidden layers are captured. If calibration is rejected no binding archive/preview is written. Accepted calibration may still produce zero admitted bindings.

Qualification: ran python -m unittest -v in /tmp/gs_pipeline on Python 3.13, NumPy 2.3.5, PyTorch 2.10.0+cpu; 12/12 passed, 0.040 s reported. Tested Git blobs qualify_asset.py e71ac58412b8216e400c4b8d760d3c893a98530d and test_qualify_asset.py 39a2b70f7015850a2776fefdb2bf3e383b2882db. The tests execute hashing, raster-grid conversion, target raster masking, preview and output I/O. Numeric stage orchestration tests replace the existing geometry/rasterizer/calibration/correspondence/surface modules with mocks. One initial mock returned a NumPy K instead of a torch tensor; fixed in the test and reran. No real PLY, CUDA, complete numeric-chain integration or real asset executed; no full combined regression suite. Network clone unavailable in this container.

Next qualification gate: run the real pipeline on RTX 4090, with prepared and provenance-checked representative assets, record per-stage timings and VRAM, inspect the residuals and source-order coverage, compare admitted bindings to observed geometry. Do not publish .gsphys or enable the Unreal deformation provider from these diagnostics. Existing correspondence uses large Unicode status arrays internally; only exported status is compact here. Surface binding only; volumetric bindings, shell mechanics, continuous gradients, source-to-runtime buffer IDs and covariance transport remain subsequent work.


## Integration regression and profiling

The test `test_asset_integration.py` runs the real geometry decoder, depth evidence decoder, calibration, upstream Sapiens projection/region policy, correspondence and surface binding on synthetic camera-local geometry. Only the hardware renderer is replaced with a test-only center compositor; it does not simulate Gaussian footprints. A known 2x scale, a nonunit target scale lock, noncentered principal point, raster resize, separate shell/background, and overlapping depth contributions exercise the data contracts together. A second fixture introduces nonlinear target-depth disagreement and must reject calibration without exporting bindings.

Run from repository root:

    python -m pip install numpy==2.3.5 Pillow
    python -m pip install torch==2.10.0 --index-url https://download.pytorch.org/whl/cpu

Set PYTHONPATH to tools/sapiens_physics_baker and tools/unreal/physics (semicolon on Windows, colon on Linux), then:

    python -m unittest discover -s tools/unreal/physics -p "test_*.py" -v

A separate path-filtered CPU workflow (`.github/workflows/gs-physics-cpu.yml`) runs this suite on GitHub Actions. Existing SPhysics workflow is unchanged. The new tests and workflow are not evidence of a successful run until a passing result is observed.

Reports now include stage timings, NumPy/Torch versions and a separate surface_bindings_present flag; acceptance still describes calibration, not runtime readiness. Existing output directories fail before expensive work, and explicit camera_K must agree with native NPZ metadata. Real CUDA, actual PLY parsing, true asset provenance and production coverage/performance still require qualification on the target machine.
