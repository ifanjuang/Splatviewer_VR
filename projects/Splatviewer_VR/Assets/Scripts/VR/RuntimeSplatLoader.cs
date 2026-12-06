// SPDX-License-Identifier: MIT
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Text;
using System.Threading.Tasks;
using GaussianSplatting.Runtime;
using Unity.Mathematics;
using UnityEngine;
using WebP;

/// <summary>
/// Loads .ply, .spz, .sog, and .spx Gaussian Splat files at runtime,
/// creating a GaussianSplatAsset in memory and assigning it to a GaussianSplatRenderer.
/// Uses Float32 quality (no chunking) for maximum simplicity.
/// </summary>
public class RuntimeSplatLoader : MonoBehaviour
{
    [Tooltip("The GaussianSplatRenderer to load splats into.")]
    public GaussianSplatRenderer targetRenderer;

    GaussianSplatAsset _currentAsset;
    string _currentFilePath;
    readonly object _preloadLock = new object();
    readonly Dictionary<string, GaussianSplatAsset> _preloadedAssets = new Dictionary<string, GaussianSplatAsset>(StringComparer.OrdinalIgnoreCase);
    readonly HashSet<string> _desiredPreloadPaths = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
    readonly List<string> _preloadQueue = new List<string>();
    Task<PreparedRuntimeAsset> _activePreloadTask;
    string _activePreloadPath;
    long _preloadCachedBytes;
    long _preloadBudgetBytes;

    /// <summary>Total bytes currently used by preloaded assets in RAM.</summary>
    public long PreloadCachedBytes { get { lock (_preloadLock) return _preloadCachedBytes; } }

    /// <summary>Absolute path of the currently loaded splat file, if any.</summary>
    public string CurrentFilePath => _currentFilePath;

    /// <summary>Maximum bytes allowed for the preload cache (0 = unlimited).</summary>
    public long PreloadBudgetBytes { get { lock (_preloadLock) return _preloadBudgetBytes; } }

    // Opt-in diagnostic until asset-sidecar import and cache qualification land.
    static readonly bool CaptureSourceIdentity = Array.Exists(Environment.GetCommandLineArgs(),
        a => string.Equals(a, "-SplatIdentity", StringComparison.OrdinalIgnoreCase));

    sealed class PreparedRuntimeAsset
    {
        public string filePath;
        public string assetName;
        public int splatCount;
        public float3 boundsMin;
        public float3 boundsMax;
        public float3 viewCenter;
        public byte[] posData;
        public byte[] otherData;
        public byte[] colorData;
        public byte[] shData;
        public string sourceSha256;
        public int[] packedToSource;

        public long TotalBytes => (long)(posData?.Length ?? 0) + (otherData?.Length ?? 0) + (colorData?.Length ?? 0) + (shData?.Length ?? 0) + 4L * (packedToSource?.Length ?? 0);
    }

    void Awake()
    {
        if (targetRenderer == null)
            targetRenderer = GetComponent<GaussianSplatRenderer>();
    }

    /// <summary>
    /// Set the RAM budget for preloading, as a fraction of total system RAM.
    /// E.g. 0.3 means 30% of system RAM. Pass 0 to disable budget limit.
    /// </summary>
    public void SetPreloadBudgetFraction(float fraction)
    {
        long totalRam = (long)SystemInfo.systemMemorySize * 1024L * 1024L; // MB → bytes
        lock (_preloadLock)
        {
            _preloadBudgetBytes = fraction > 0f ? (long)(totalRam * Mathf.Clamp01(fraction)) : 0;
        }
        Debug.Log($"[RuntimeSplatLoader] Preload budget set to {_preloadBudgetBytes / (1024 * 1024)}MB ({fraction:P0} of {SystemInfo.systemMemorySize}MB RAM)");
    }

    /// <summary>
    /// Estimate the in-memory size (bytes) of a splat file once decoded to Float32 quality.
    /// Uses file size as a heuristic since the exact splat count isn't known without reading.
    /// </summary>
    public static long EstimateAssetBytes(string filePath)
    {
        try
        {
            var fi = new FileInfo(filePath);
            if (!fi.Exists) return 0;
            string ext = fi.Extension.ToLowerInvariant();

            // Estimate splat count from file size:
            // PLY: ~244 bytes/splat on disk (with SH), decompressed ~232 bytes/splat in RAM
            // SPZ: ~22 bytes/splat compressed, ~232 bytes/splat in RAM
            // SPX: variable block-based, typically 3-5x compression
            // SOG: similar to SPZ
            // RAM per splat (Float32): pos(12) + other(16) + color(16) + SH(192) = 236 bytes
            long ramPerSplat = 236 + (CaptureSourceIdentity && ext == ".ply" ? 4 : 0);

            long diskSize = fi.Length;
            long estimatedSplats;

            if (ext == ".ply")
                estimatedSplats = diskSize / 244;      // rough PLY density
            else if (ext == ".spz")
                estimatedSplats = diskSize / 22;        // SPZ is heavily compressed
            else if (ext == ".spx")
                estimatedSplats = diskSize / 30;        // SPX block compression
            else if (ext == ".sog")
                estimatedSplats = diskSize / 25;        // SOG similar to SPZ
            else
                estimatedSplats = diskSize / 100;       // fallback

            return Math.Max(estimatedSplats, 1) * ramPerSplat;
        }
        catch
        {
            return 100L * 1024 * 1024; // fallback: assume 100MB
        }
    }

    public static bool IsSupportedFileExtension(string filePath)
    {
        string ext = Path.GetExtension(filePath).ToLowerInvariant();
        return ext == ".ply" || ext == ".spz" || ext == ".sog" || ext == ".spx";
    }

    public void SetPreloadTargets(IEnumerable<string> filePaths)
    {
        var desired = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        if (filePaths != null)
        {
            foreach (string filePath in filePaths)
            {
                if (!string.IsNullOrWhiteSpace(filePath))
                    desired.Add(filePath);
            }
        }

        List<GaussianSplatAsset> staleAssets = null;
        List<string> staleAssetPaths = null;

        lock (_preloadLock)
        {
            _desiredPreloadPaths.Clear();
            foreach (string filePath in desired)
                _desiredPreloadPaths.Add(filePath);

            foreach (var kvp in _preloadedAssets)
            {
                if (_desiredPreloadPaths.Contains(kvp.Key) || PathsEqual(kvp.Key, _currentFilePath))
                    continue;

                staleAssets ??= new List<GaussianSplatAsset>();
                staleAssetPaths ??= new List<string>();
                staleAssets.Add(kvp.Value);
                staleAssetPaths.Add(kvp.Key);
            }
            if (staleAssetPaths != null)
            {
                foreach (string filePath in staleAssetPaths)
                {
                    _preloadedAssets.Remove(filePath);
                    _preloadCachedBytes -= EstimateAssetBytes(filePath);
                }
                if (_preloadCachedBytes < 0) _preloadCachedBytes = 0;
            }

            // Remove queued entries that are no longer desired
            _preloadQueue.RemoveAll(p => !_desiredPreloadPaths.Contains(p));
        }

        if (staleAssets != null)
        {
            foreach (var asset in staleAssets)
            {
                if (asset != null)
                    Destroy(asset);
            }
        }
    }

    public void BeginPreload(string filePath)
    {
        if (string.IsNullOrWhiteSpace(filePath) || !File.Exists(filePath) || !IsSupportedFileExtension(filePath))
            return;

        lock (_preloadLock)
        {
            if (_preloadedAssets.ContainsKey(filePath) || PathsEqual(filePath, _currentFilePath))
                return;
            if (PathsEqual(filePath, _activePreloadPath))
                return;
            if (_preloadQueue.FindIndex(p => PathsEqual(p, filePath)) >= 0)
                return;

            _preloadQueue.Add(filePath);
        }
    }

    void StartNextPreload()
    {
        lock (_preloadLock)
        {
            if (_activePreloadTask != null)
                return;

            while (_preloadQueue.Count > 0)
            {
                string next = _preloadQueue[0];
                _preloadQueue.RemoveAt(0);

                // Skip if already cached, already current, or no longer desired
                if (_preloadedAssets.ContainsKey(next) || PathsEqual(next, _currentFilePath) || !_desiredPreloadPaths.Contains(next))
                    continue;

                // Check RAM budget before starting
                if (_preloadBudgetBytes > 0)
                {
                    long estimatedCost = EstimateAssetBytes(next);
                    if (_preloadCachedBytes + estimatedCost > _preloadBudgetBytes)
                    {
                        Debug.Log($"[RuntimeSplatLoader] Preload SKIPPED \"{Path.GetFileName(next)}\" — budget full ({_preloadCachedBytes / (1024 * 1024)}MB / {_preloadBudgetBytes / (1024 * 1024)}MB)");
                        continue;
                    }
                }

                _activePreloadPath = next;
                string fileName = Path.GetFileName(next);
                Debug.Log($"[RuntimeSplatLoader] Preload STARTED for \"{fileName}\"");
                _activePreloadTask = Task.Run(() =>
                {
                    var sw = System.Diagnostics.Stopwatch.StartNew();
                    var result = BuildPreparedRuntimeAsset(next);
                    Debug.Log($"[RuntimeSplatLoader] Preload background work DONE for \"{fileName}\" in {sw.ElapsedMilliseconds}ms");
                    return result;
                });
                return;
            }
        }
    }

    public void PumpCompletedPreloads(int maxToFinalize = 1)
    {
        // Check if the active background task has finished
        Task<PreparedRuntimeAsset> finishedTask = null;
        string finishedPath = null;

        lock (_preloadLock)
        {
            if (_activePreloadTask != null && _activePreloadTask.IsCompleted)
            {
                finishedTask = _activePreloadTask;
                finishedPath = _activePreloadPath;
                _activePreloadTask = null;
                _activePreloadPath = null;
            }
        }

        if (finishedTask != null)
        {
            PreparedRuntimeAsset prepared = null;
            Exception error = null;
            try
            {
                prepared = finishedTask.GetAwaiter().GetResult();
            }
            catch (Exception ex)
            {
                error = ex;
            }

            bool shouldKeep;
            lock (_preloadLock)
            {
                shouldKeep = _desiredPreloadPaths.Contains(finishedPath);
            }

            if (error != null)
            {
                Debug.LogWarning($"[RuntimeSplatLoader] Preload failed for {finishedPath}: {error.Message}");
            }
            else if (shouldKeep && prepared != null)
            {
                var asset = CreateRuntimeAsset(prepared);
                long assetBytes = prepared.TotalBytes;
                bool keepAsset = false;
                lock (_preloadLock)
                {
                    if (_desiredPreloadPaths.Contains(finishedPath) && !_preloadedAssets.ContainsKey(finishedPath))
                    {
                        _preloadedAssets.Add(finishedPath, asset);
                        _preloadCachedBytes += assetBytes;
                        keepAsset = true;
                    }
                }

                if (keepAsset)
                    Debug.Log($"[RuntimeSplatLoader] Preload FINALIZED \"{Path.GetFileName(finishedPath)}\" into cache");
                else
                    Destroy(asset);
            }
        }

        // Start next queued preload if nothing is in flight
        StartNextPreload();
    }

    /// <summary>Load a .ply, .spz, or bundled .sog file from disk and display it.</summary>
    public bool LoadFile(string filePath)
    {
        if (!File.Exists(filePath))
        {
            Debug.LogError($"[RuntimeSplatLoader] File not found: {filePath}");
            return false;
        }

        if (!IsSupportedFileExtension(filePath))
        {
            Debug.LogError($"[RuntimeSplatLoader] Unsupported format: {Path.GetExtension(filePath)}");
            return false;
        }

        try
        {
            var sw = System.Diagnostics.Stopwatch.StartNew();
            var asset = GetOrCreateAsset(filePath);
            if (asset == null)
                return false;

            AssignCurrentAsset(filePath, asset);
            Debug.Log($"[RuntimeSplatLoader] Loaded \"{asset.name}\" ({asset.splatCount:N0} splats) in {sw.ElapsedMilliseconds}ms");
            return true;
        }
        catch (Exception ex)
        {
            Debug.LogError($"[RuntimeSplatLoader] Failed to load {filePath}: {ex}");
            return false;
        }
    }


    // ── Movie Mode ──────────────────────────────────────────────────────────

    GaussianSplatAsset[] _movieFrames;

    /// <summary>True while movie frames are loaded and ready.</summary>
    public bool IsMovieReady => _movieFrames != null && _movieFrames.Length > 0;

    /// <summary>Number of loaded movie frames.</summary>
    public int MovieFrameCount => _movieFrames?.Length ?? 0;

    /// <summary>
    /// Estimate total RAM needed to load all files. Returns bytes.
    /// </summary>
    public static long EstimateTotalBytes(IReadOnlyList<string> files)
    {
        long total = 0;
        for (int i = 0; i < files.Count; i++)
            total += EstimateAssetBytes(files[i]);
        return total;
    }

    /// <summary>
    /// Check whether there is enough free system RAM (estimated) to load all files.
    /// Returns (fitsInRam, estimatedBytes, availableBytes).
    /// </summary>
    public static (bool fits, long estimatedBytes, long availableBytes) CheckMovieRamFit(IReadOnlyList<string> files)
    {
        long estimated = EstimateTotalBytes(files);
        // Use 80% of total system RAM as the ceiling
        long available = (long)SystemInfo.systemMemorySize * 1024L * 1024L * 80L / 100L;
        return (estimated <= available, estimated, available);
    }

    /// <summary>
    /// Progressively load all files into movie frames on a background thread.
    /// Call PumpMovieLoad() each frame to finalize completed frames.
    /// The onProgress callback receives (loadedCount, totalCount).
    /// Returns false if loading cannot start.
    /// </summary>
    public bool BeginMovieLoad(IReadOnlyList<string> files, Action<int, int> onProgress)
    {
        StopMovie();

        _movieLoadFiles = new List<string>(files);
        _movieLoadTotal = files.Count;
        _movieLoadDone = 0;
        _movieLaunchNext = 0;
        _movieLoadFailed = false;
        _movieLoadProgress = onProgress;
        _movieLoadResults = new GaussianSplatAsset[files.Count];
        _movieLoadTasks = new Task<PreparedRuntimeAsset>[files.Count];
        _movieLoadStopwatch = System.Diagnostics.Stopwatch.StartNew();
        _movieLastError = null;

        _movieMaxConcurrency = DetermineMovieConcurrency(files);

        // Pre-launch up to 2x concurrency so the thread-pool never starves
        // while we wait for in-order finalization.
        int initialBatch = Math.Min(_movieMaxConcurrency * 2, files.Count);
        for (int i = 0; i < initialBatch; i++)
            LaunchMovieTask(i);
        _movieLaunchNext = initialBatch;

        Debug.Log($"[RuntimeSplatLoader] Movie decode started: {files.Count} frames, {_movieMaxConcurrency} parallel workers");
        return true;
    }

    void LaunchMovieTask(int index)
    {
        string filePath = _movieLoadFiles[index];
        string fileName = Path.GetFileName(filePath);
        _movieLoadTasks[index] = Task.Run(() =>
        {
            var sw = System.Diagnostics.Stopwatch.StartNew();
            var result = BuildPreparedRuntimeAsset(filePath);
            Debug.Log($"[RuntimeSplatLoader] Movie frame \"{fileName}\" decoded in {sw.ElapsedMilliseconds}ms");
            return result;
        });
    }

    /// <summary>
    /// Pump movie loading each frame. Returns true when all frames are loaded.
    /// </summary>
    public bool PumpMovieLoad()
    {
        if (_movieLoadFiles == null)
            return true; // nothing to do

        // Finalize as many completed frames as possible (in order)
        while (_movieLoadDone < _movieLoadTotal)
        {
            var task = _movieLoadTasks[_movieLoadDone];
            if (!task.IsCompleted) break;

            PreparedRuntimeAsset prepared = null;
            try
            {
                prepared = task.GetAwaiter().GetResult();
            }
            catch (Exception ex)
            {
                string failedPath = _movieLoadFiles[_movieLoadDone];
                Debug.LogWarning($"[RuntimeSplatLoader] Movie worker failed for frame {_movieLoadDone} ({Path.GetFileName(failedPath)}): {ex.Message}. Retrying synchronously.");

                try
                {
                    prepared = BuildPreparedRuntimeAsset(failedPath);
                    Debug.Log($"[RuntimeSplatLoader] Movie retry succeeded for frame {_movieLoadDone} ({Path.GetFileName(failedPath)})");
                }
                catch (Exception retryEx)
                {
                    _movieLastError = $"{Path.GetFileName(failedPath)}: {retryEx.Message}";
                    Debug.LogError($"[RuntimeSplatLoader] Movie load failed for frame {_movieLoadDone} ({Path.GetFileName(failedPath)}): {retryEx.Message}");
                    _movieLoadFailed = true;
                }
            }

            if (prepared != null && !_movieLoadFailed)
            {
                _movieLoadResults[_movieLoadDone] = CreateRuntimeAsset(prepared);
            }

            _movieLoadDone++;
            _movieLoadProgress?.Invoke(_movieLoadDone, _movieLoadTotal);

            if (_movieLoadFailed) break;
        }

        // Top-up the worker pool independently of finalization order.
        // This avoids stalling launches when an early frame is slow but
        // later frames have already completed.
        if (!_movieLoadFailed)
        {
            int maxInFlight = _movieMaxConcurrency * 2;
            while (_movieLaunchNext < _movieLoadTotal &&
                   _movieLaunchNext - _movieLoadDone < maxInFlight)
            {
                LaunchMovieTask(_movieLaunchNext);
                _movieLaunchNext++;
            }
        }

        if (_movieLoadFailed || _movieLoadDone >= _movieLoadTotal)
        {
            // Finished (or failed)
            if (!_movieLoadFailed)
            {
                _movieFrames = _movieLoadResults;
                _movieLoadStopwatch?.Stop();
                long elapsedMs = _movieLoadStopwatch?.ElapsedMilliseconds ?? 0;
                float elapsedSec = elapsedMs / 1000f;
                float avgMs = _movieFrames.Length > 0 ? (float)elapsedMs / _movieFrames.Length : 0;
                Debug.Log($"[RuntimeSplatLoader] Movie loaded: {_movieFrames.Length} frames in {elapsedSec:F1}s ({avgMs:F0}ms/frame avg, {_movieMaxConcurrency} workers)");
            }
            else
            {
                // Clean up partial results
                for (int i = 0; i < _movieLoadResults.Length; i++)
                {
                    if (_movieLoadResults[i] != null)
                        Destroy(_movieLoadResults[i]);
                }
                _movieLoadResults = null;
                if (!string.IsNullOrEmpty(_movieLastError))
                    Debug.LogError($"[RuntimeSplatLoader] Movie load aborted: {_movieLastError}");
            }

            _movieLoadFiles = null;
            _movieLoadTasks = null;
            _movieLoadProgress = null;
            return true;
        }

        return false;
    }

    /// <summary>Show a specific movie frame by index (instant swap, no loading).</summary>
    public void ShowMovieFrame(int frameIndex)
    {
        if (_movieFrames == null || frameIndex < 0 || frameIndex >= _movieFrames.Length)
            return;

        var asset = _movieFrames[frameIndex];
        if (asset == null) return;

        _currentAsset = asset;
        _currentFilePath = null;
        targetRenderer.m_Asset = asset;
    }

    /// <summary>Release all movie frames from RAM.</summary>
    public void StopMovie()
    {
        if (_movieFrames != null)
        {
            for (int i = 0; i < _movieFrames.Length; i++)
            {
                if (_movieFrames[i] != null && !ReferenceEquals(_movieFrames[i], _currentAsset))
                    Destroy(_movieFrames[i]);
            }
            _movieFrames = null;
            Debug.Log("[RuntimeSplatLoader] Movie frames released");
        }

        // Cancel any in-progress movie load
        _movieLoadFiles = null;
        _movieLoadTasks = null;
        _movieLoadResults = null;
        _movieLoadProgress = null;
        _movieLastError = null;
    }

    public string MovieLastError => _movieLastError;

    static int DetermineMovieConcurrency(IReadOnlyList<string> files)
    {
        // Use all available cores. The native WebP decoder is thread-safe
        // for independent calls, and file I/O + morton + packing all
        // benefit from full parallelism.
        return Math.Max(2, Environment.ProcessorCount);
    }

    internal static byte[] DecodeWebPImage(byte[] webpBytes, out int width, out int height, string debugName)
    {
        // libwebp native decode is thread-safe for independent calls –
        // each invocation allocates its own decoder, so no lock needed.
        Texture2DExt.GetWebPDimensions(webpBytes, out width, out height);
        Error error;
        byte[] rgba = Texture2DExt.LoadRGBAFromWebP(webpBytes, ref width, ref height, false, out error);
        if (error != Error.Success || rgba == null)
            throw new Exception($"Failed to decode WebP image {debugName}: {error}");

        return rgba;
    }

    // Movie loading state
    List<string> _movieLoadFiles;
    GaussianSplatAsset[] _movieLoadResults;
    Task<PreparedRuntimeAsset>[] _movieLoadTasks;
    Action<int, int> _movieLoadProgress;
    int _movieLoadTotal;
    int _movieLoadDone;
    int _movieLaunchNext;
    int _movieMaxConcurrency;
    bool _movieLoadFailed;
    System.Diagnostics.Stopwatch _movieLoadStopwatch;
    string _movieLastError;

    // ── End Movie Mode ────────────────────────────────────────────────────────


    void OnDestroy()
    {
        StopMovie();

        var toDestroy = new List<GaussianSplatAsset>();
        lock (_preloadLock)
        {
            foreach (var asset in _preloadedAssets.Values)
            {
                if (asset != null && !toDestroy.Contains(asset))
                    toDestroy.Add(asset);
            }
            _preloadedAssets.Clear();
            _preloadQueue.Clear();
            _desiredPreloadPaths.Clear();
            _activePreloadTask = null;
            _activePreloadPath = null;
            _preloadCachedBytes = 0;
        }

        if (_currentAsset != null && !toDestroy.Contains(_currentAsset))
            toDestroy.Add(_currentAsset);

        foreach (var asset in toDestroy)
        {
            if (asset != null)
                Destroy(asset);
        }
    }

    GaussianSplatAsset GetOrCreateAsset(string filePath)
    {
        string fileName = Path.GetFileName(filePath);
        GaussianSplatAsset cachedAsset;
        lock (_preloadLock)
        {
            if (_preloadedAssets.TryGetValue(filePath, out cachedAsset))
            {
                Debug.Log($"[RuntimeSplatLoader] CACHE HIT for \"{fileName}\" — returning preloaded asset");
                return cachedAsset;
            }
        }

        // Check if this file is the one currently being preloaded
        Task<PreparedRuntimeAsset> activeTask = null;
        lock (_preloadLock)
        {
            if (PathsEqual(filePath, _activePreloadPath) && _activePreloadTask != null)
            {
                activeTask = _activePreloadTask;
                _activePreloadTask = null;
                _activePreloadPath = null;
            }
        }

        PreparedRuntimeAsset prepared;
        if (activeTask != null)
        {
            bool alreadyDone = activeTask.IsCompleted;
            Debug.Log($"[RuntimeSplatLoader] TASK WAIT for \"{fileName}\" (already completed: {alreadyDone})");
            prepared = activeTask.GetAwaiter().GetResult();
        }
        else
        {
            Debug.Log($"[RuntimeSplatLoader] SYNC BUILD for \"{fileName}\" — no preload available");
            prepared = BuildPreparedRuntimeAsset(filePath);
        }

        if (prepared == null)
            return null;

        var asset = CreateRuntimeAsset(prepared);
        bool cacheAsset;
        GaussianSplatAsset duplicateAsset = null;
        lock (_preloadLock)
        {
            cacheAsset = _desiredPreloadPaths.Contains(filePath);
            if (cacheAsset && !_preloadedAssets.ContainsKey(filePath))
                _preloadedAssets.Add(filePath, asset);
            else if (_preloadedAssets.TryGetValue(filePath, out cachedAsset))
            {
                cacheAsset = false;
                duplicateAsset = asset;
                asset = cachedAsset;
            }
        }

        if (duplicateAsset != null)
            Destroy(duplicateAsset);

        return asset;
    }

    static PreparedRuntimeAsset BuildPreparedRuntimeAsset(string filePath)
    {
        var swStep = System.Diagnostics.Stopwatch.StartNew();

        string sourceSha256 = null;
        bool capture = CaptureSourceIdentity && string.Equals(Path.GetExtension(filePath), ".ply", StringComparison.OrdinalIgnoreCase);
        var splats = capture ? ReadPlyWithIdentity(filePath, out sourceSha256) : ReadInputSplats(filePath);
        if (splats == null || splats.Length == 0)
            return null;
        long msRead = swStep.ElapsedMilliseconds;

        swStep.Restart();
        MortonReorderCore(splats, capture, out float3 bMin, out float3 bMax, out int[] packedToSource);
        long msMorton = swStep.ElapsedMilliseconds;

        swStep.Restart();
        var result = new PreparedRuntimeAsset
        {
            filePath = filePath,
            assetName = Path.GetFileNameWithoutExtension(filePath),
            splatCount = splats.Length,
            boundsMin = bMin,
            boundsMax = bMax,
            viewCenter = ComputeViewCenter(splats, bMin, bMax),
            posData = PackPositions(splats),
            otherData = PackOther(splats),
            colorData = PackColor(splats),
            shData = PackSH(splats),
            sourceSha256 = sourceSha256,
            packedToSource = packedToSource
        };
        long msPack = swStep.ElapsedMilliseconds;

        Debug.Log($"[RuntimeSplatLoader] \"{Path.GetFileName(filePath)}\" breakdown: read={msRead}ms morton={msMorton}ms pack={msPack}ms ({splats.Length:N0} splats)");
        return result;
    }

    static SplatData[] ReadInputSplats(string filePath)
    {
        string ext = Path.GetExtension(filePath).ToLowerInvariant();
        return ext == ".spz"
            ? ReadSpz(filePath)
            : ext == ".sog"
                ? PlayCanvasSogReader.ReadFile(filePath)
                : ext == ".spx"
                    ? SpxReader.ReadFile(filePath)
                    : ReadPly(filePath);
    }

    static GaussianSplatAsset CreateRuntimeAsset(PreparedRuntimeAsset prepared)
    {
        var asset = ScriptableObject.CreateInstance<GaussianSplatAsset>();
        asset.Initialize(
            prepared.splatCount,
            GaussianSplatAsset.VectorFormat.Float32,
            GaussianSplatAsset.VectorFormat.Float32,
            GaussianSplatAsset.ColorFormat.Float32x4,
            GaussianSplatAsset.SHFormat.Float32,
            (Vector3)prepared.boundsMin, (Vector3)prepared.boundsMax, null
        );
        asset.name = prepared.assetName;
        asset.runtimeViewCenter = (Vector3)prepared.viewCenter;
        asset.hasRuntimeViewCenter = true;
        asset.runtimePosData = prepared.posData;
        asset.runtimeOtherData = prepared.otherData;
        asset.runtimeColorData = prepared.colorData;
        asset.runtimeSHData = prepared.shData;
        if (prepared.packedToSource != null)
            asset.SetRuntimeSourceRows(prepared.sourceSha256, prepared.packedToSource);
        asset.SetDataHash(new Hash128((uint)prepared.splatCount, (uint)GaussianSplatAsset.kCurrentVersion, 0, (uint)prepared.filePath.GetHashCode()));
        return asset;
    }

    void AssignCurrentAsset(string filePath, GaussianSplatAsset asset)
    {
        if (_currentAsset != null && !ReferenceEquals(_currentAsset, asset) && !IsCachedAsset(_currentFilePath, _currentAsset))
            Destroy(_currentAsset);

        _currentAsset = asset;
        _currentFilePath = filePath;
        targetRenderer.m_Asset = _currentAsset;
    }

    bool IsCachedAsset(string filePath, GaussianSplatAsset asset)
    {
        if (string.IsNullOrWhiteSpace(filePath) || asset == null)
            return false;

        lock (_preloadLock)
        {
            return _preloadedAssets.TryGetValue(filePath, out var cachedAsset) && ReferenceEquals(cachedAsset, asset);
        }
    }

    static bool PathsEqual(string lhs, string rhs)
    {
        return string.Equals(lhs, rhs, StringComparison.OrdinalIgnoreCase);
    }

    // ── PLY Reader ────────────────────────────────────────────────────────────

    internal struct SplatData
    {
        public float3 pos;
        public float3 dc0;     // color after SH0ToColor (ready for texture)
        public float opacity;  // [0,1] after Sigmoid (ready for texture)
        public float3 scale;   // linearized scale (after exp)
        public float4 rot;     // packed smallest-3 rotation from PackSmallest3Rotation
        public float3[] sh;    // SH bands 1-15, interleaved (R,G,B) per band (may be null)
    }

    static string ReadPlyHeaderLine(Stream stream, ref int total)
    {
        var line = new StringBuilder();
        while (true)
        {
            int b = stream.ReadByte();
            if (b < 0 || ++total > 65536) throw new InvalidDataException("Invalid or oversized PLY header");
            if (b == 10) return line.ToString().TrimEnd('\r');
            line.Append((char)b);
        }
    }

    static int PlyScalarSize(string type)
    {
        switch (type)
        {
            case "char": case "int8": case "uchar": case "uint8": return 1;
            case "short": case "int16": case "ushort": case "uint16": return 2;
            case "int": case "int32": case "uint": case "uint32": case "float": case "float32": return 4;
            case "double": case "float64": return 8;
            default: throw new InvalidDataException("Unsupported PLY scalar: " + type);
        }
    }

    static float ReadPlyScalar(byte[] data, int offset, string type)
    {
        switch (type)
        {
            case "char": case "int8": return unchecked((sbyte)data[offset]);
            case "uchar": case "uint8": return data[offset];
            case "short": case "int16": return BitConverter.ToInt16(data, offset);
            case "ushort": case "uint16": return BitConverter.ToUInt16(data, offset);
            case "int": case "int32": return BitConverter.ToInt32(data, offset);
            case "uint": case "uint32": return BitConverter.ToUInt32(data, offset);
            case "float": case "float32": return BitConverter.ToSingle(data, offset);
            case "double": case "float64": return (float)BitConverter.ToDouble(data, offset);
            default: throw new InvalidDataException("Unsupported PLY scalar: " + type);
        }
    }

    static SplatData[] ReadPly(string path)
    {
        using var fs = new FileStream(path, FileMode.Open, FileAccess.Read);
        return ReadPlyCore(fs);
    }

    static SplatData[] ReadPlyWithIdentity(string path, out string sha256)
    {
        // Windows: hold the same read-only handle with no write/delete sharing.
        // Hash every original byte, including metadata elements, then decode.
        using var fs = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read);
        using var sha = System.Security.Cryptography.SHA256.Create();
        sha256 = BitConverter.ToString(sha.ComputeHash(fs)).Replace("-", "").ToLowerInvariant();
        fs.Position = 0;
        return ReadPlyCore(fs);
    }

    static SplatData[] ReadPlyCore(FileStream fs)
    {
        using var reader = new BinaryReader(fs, Encoding.ASCII, true);

        // Read exact header bytes; do not scan binary payload for a marker.
        var props = new List<string>();
        var types = new List<string>();
        var offsets = new List<int>();
        int vertexCount = 0, vertexBytes = 0;
        bool inVertex = false, seenVertex = false, binary = false;
        int headerBytes = 0;
        if (ReadPlyHeaderLine(fs, ref headerBytes) != "ply")
            throw new InvalidDataException("Invalid PLY magic");
        while (true)
        {
            string line = ReadPlyHeaderLine(fs, ref headerBytes);
            var parts = line.Split(new[] { ' ', '\t' }, StringSplitOptions.RemoveEmptyEntries);
            if (parts.Length == 0) continue;
            if (parts[0] == "end_header") break;
            if (parts[0] == "format")
                binary = parts.Length == 3 && parts[1] == "binary_little_endian" && parts[2] == "1.0";
            else if (parts[0] == "element")
            {
                if (parts.Length != 3 || !int.TryParse(parts[2], out int count) || count < 0)
                    throw new InvalidDataException("Invalid PLY element");
                inVertex = parts[1] == "vertex";
                if (inVertex)
                {
                    if (seenVertex) throw new InvalidDataException("Duplicate PLY vertex element");
                    seenVertex = true;
                    vertexCount = count;
                }
                else if (!seenVertex && count != 0)
                    throw new InvalidDataException("PLY vertex must precede nonempty elements");
            }
            else if (parts[0] == "property" && inVertex)
            {
                if (parts.Length != 3 || props.Contains(parts[2]))
                    throw new InvalidDataException("Unsupported or duplicate PLY vertex property");
                offsets.Add(vertexBytes);
                vertexBytes = checked(vertexBytes + PlyScalarSize(parts[1]));
                types.Add(parts[1]);
                props.Add(parts[2]);
            }
        }
        if (!binary || vertexCount <= 0 || vertexBytes == 0)
            throw new InvalidDataException("Expected binary little-endian Gaussian PLY");
        if ((long)vertexCount * vertexBytes > fs.Length - fs.Position)
            throw new InvalidDataException("Truncated PLY vertex data");

        var propIdx = new Dictionary<string, int>();
        for (int i = 0; i < props.Count; i++) propIdx.Add(props[i], i);
        foreach (string required in new[] { "x", "y", "z", "f_dc_0", "f_dc_1", "f_dc_2", "opacity", "scale_0", "scale_1", "scale_2", "rot_0", "rot_1", "rot_2", "rot_3" })
            if (!propIdx.ContainsKey(required)) throw new InvalidDataException("Missing Gaussian PLY property: " + required);
        int shCount = 0;
        foreach (string name in props)
            if (name.StartsWith("f_rest_", StringComparison.Ordinal)) shCount++;
        if (shCount != 0 && shCount != 9 && shCount != 24 && shCount != 45)
            throw new InvalidDataException("Unsupported PLY SH coefficient count: " + shCount);
        int shPerChannel = shCount / 3;
        for (int i = 0; i < shCount; i++)
            if (!propIdx.ContainsKey("f_rest_" + i)) throw new InvalidDataException("Noncontiguous PLY SH properties");

        // Pre-resolve property indices (avoids per-vertex dictionary lookups + string allocations)
        int iX = propIdx.TryGetValue("x", out int _pi) ? _pi : -1;
        int iY = propIdx.TryGetValue("y", out _pi) ? _pi : -1;
        int iZ = propIdx.TryGetValue("z", out _pi) ? _pi : -1;
        int iDc0 = propIdx.TryGetValue("f_dc_0", out _pi) ? _pi : -1;
        int iDc1 = propIdx.TryGetValue("f_dc_1", out _pi) ? _pi : -1;
        int iDc2 = propIdx.TryGetValue("f_dc_2", out _pi) ? _pi : -1;
        int iOpacity = propIdx.TryGetValue("opacity", out _pi) ? _pi : -1;
        int iScale0 = propIdx.TryGetValue("scale_0", out _pi) ? _pi : -1;
        int iScale1 = propIdx.TryGetValue("scale_1", out _pi) ? _pi : -1;
        int iScale2 = propIdx.TryGetValue("scale_2", out _pi) ? _pi : -1;
        int iRot0 = propIdx.TryGetValue("rot_0", out _pi) ? _pi : -1;
        int iRot1 = propIdx.TryGetValue("rot_1", out _pi) ? _pi : -1;
        int iRot2 = propIdx.TryGetValue("rot_2", out _pi) ? _pi : -1;
        int iRot3 = propIdx.TryGetValue("rot_3", out _pi) ? _pi : -1;

        int[] shIdx = null;
        if (shCount > 0)
        {
            shIdx = new int[45];
            for (int j = 0; j < 45; j++)
                shIdx[j] = propIdx.TryGetValue($"f_rest_{j}", out _pi) ? _pi : -1;
        }

        // Bounded blocks avoid holding a second full copy of the input file.
        int rowsPerBlock = Math.Max(1, (1024 * 1024) / vertexBytes);
        var block = new byte[checked(rowsPerBlock * vertexBytes)];
        var splats = new SplatData[vertexCount];
        var floatBuf = new float[props.Count];
        bool allFloat = types.TrueForAll(t => t == "float" || t == "float32");
        for (int v = 0; v < vertexCount; v++)
        {
            int row = v % rowsPerBlock;
            if (row == 0)
            {
                int remaining = Math.Min(rowsPerBlock, vertexCount - v) * vertexBytes;
                int read = 0;
                while (read < remaining)
                {
                    int got = fs.Read(block, read, remaining - read);
                    if (got <= 0) throw new InvalidDataException("Truncated PLY vertex data");
                    read += got;
                }
            }
            int baseOffset = row * vertexBytes;
            if (allFloat)
                Buffer.BlockCopy(block, baseOffset, floatBuf, 0, vertexBytes);
            else
                for (int k = 0; k < props.Count; k++)
                    floatBuf[k] = ReadPlyScalar(block, baseOffset + offsets[k], types[k]);

            ref SplatData s = ref splats[v];

            s.pos = GaussianUtils.MirrorPositionX(new float3(
                iX >= 0 ? floatBuf[iX] : 0f,
                iY >= 0 ? floatBuf[iY] : 0f,
                iZ >= 0 ? floatBuf[iZ] : 0f
            ));

            float3 rawDc0 = new float3(
                iDc0 >= 0 ? floatBuf[iDc0] : 0f,
                iDc1 >= 0 ? floatBuf[iDc1] : 0f,
                iDc2 >= 0 ? floatBuf[iDc2] : 0f
            );
            s.dc0 = GaussianUtils.SH0ToColor(rawDc0);

            s.opacity = GaussianUtils.Sigmoid(iOpacity >= 0 ? floatBuf[iOpacity] : 0f);

            s.scale = GaussianUtils.LinearScale(new float3(
                iScale0 >= 0 ? floatBuf[iScale0] : 0f,
                iScale1 >= 0 ? floatBuf[iScale1] : 0f,
                iScale2 >= 0 ? floatBuf[iScale2] : 0f
            ));

            float4 q = new float4(
                iRot0 >= 0 ? floatBuf[iRot0] : 1f,
                iRot1 >= 0 ? floatBuf[iRot1] : 0f,
                iRot2 >= 0 ? floatBuf[iRot2] : 0f,
                iRot3 >= 0 ? floatBuf[iRot3] : 0f
            );
            q = GaussianUtils.NormalizeSwizzleRotation(q);
            q = GaussianUtils.MirrorRotationX(q);
            s.rot = GaussianUtils.PackSmallest3Rotation(q);

            if (shIdx != null)
            {
                s.sh = new float3[15];
                for (int j = 0; j < shPerChannel; j++)
                {
                    float sr = floatBuf[shIdx[j]];
                    float sg = floatBuf[shIdx[j + shPerChannel]];
                    float sb = floatBuf[shIdx[j + 2 * shPerChannel]];
                    s.sh[j] = GaussianUtils.MirrorSHCoefficientX(j, new float3(sr, sg, sb));
                }
            }
        }

        return splats;
    }

    // ── SPZ Reader ────────────────────────────────────────────────────────────

    static SplatData[] ReadSpz(string path)
    {
        using var fs = new FileStream(path, FileMode.Open, FileAccess.Read);
        using var gz = new GZipStream(fs, CompressionMode.Decompress);
        // Read and validate the header before allocating the payload.
        var header = new byte[16];
        ReadSpzExactly(gz, header, 0, header.Length);
        uint magic = BitConverter.ToUInt32(header, 0);
        uint version = BitConverter.ToUInt32(header, 4);
        uint numPoints = BitConverter.ToUInt32(header, 8);
        if (magic != 0x5053474E)
            throw new InvalidDataException("Invalid SPZ magic");
        if (version < 2 || version > 3)
            throw new InvalidDataException($"Unsupported gzip SPZ version: {version}");
        if (numPoints == 0 || numPoints > 10_000_000)
            throw new InvalidDataException($"Invalid SPZ point count: {numPoints}");
        int shLevel = header[12];
        int fractBits = header[13];
        if (shLevel > 3 || fractBits > 24 || (header[14] & ~1) != 0)
            throw new InvalidDataException("Unsupported SPZ degree, fractional bits or flags");
        float fractScale = 1.0f / (1 << fractBits);
        int shCoeffs = (shLevel + 1) * (shLevel + 1) - 1;
        int n = (int)numPoints;
        int rotationBytes = version == 3 ? 4 : 3;
        int expectedBytes = checked(16 + n * (16 + rotationBytes + 3 * shCoeffs));
        byte[] raw = new byte[expectedBytes];
        Buffer.BlockCopy(header, 0, raw, 0, 16);
        ReadSpzExactly(gz, raw, 16, expectedBytes - 16);
        if (gz.ReadByte() != -1)
            throw new InvalidDataException("Unexpected trailing SPZ payload");

        // Structure-of-arrays layout after header
        int off = 16;
        int posOff = off;           off += n * 9;
        int alphaOff = off;         off += n * 1;
        int colorOff = off;         off += n * 3;
        int scaleOff = off;         off += n * 3;
        int rotOff = off;           off += n * rotationBytes;
        int shOff = off;

        var splats = new SplatData[n];

        for (int i = 0; i < n; i++)
        {
            ref SplatData s = ref splats[i];

            // Position: 3 × 24-bit signed integer, scaled by fractScale
            int pBase = posOff + i * 9;
            s.pos = GaussianUtils.MirrorPositionX(new float3(
                SignExtend24(raw[pBase + 0] | (raw[pBase + 1] << 8) | (raw[pBase + 2] << 16)) * fractScale,
                SignExtend24(raw[pBase + 3] | (raw[pBase + 4] << 8) | (raw[pBase + 5] << 16)) * fractScale,
                SignExtend24(raw[pBase + 6] | (raw[pBase + 7] << 8) | (raw[pBase + 8] << 16)) * fractScale
            ));

            // Alpha: 1 byte [0,255] → [0,1]
            s.opacity = raw[alphaOff + i] / 255f;

            // Color: 3 bytes RGB → SH DC0 space → SH0ToColor
            int cBase = colorOff + i * 3;
            float3 col = new float3(raw[cBase], raw[cBase + 1], raw[cBase + 2]) / 255f - 0.5f;
            col /= 0.15f; // back to SH coefficient space
            s.dc0 = GaussianUtils.SH0ToColor(col);

            // Scale: 3 bytes → log scale → exp
            int sBase = scaleOff + i * 3;
            float3 logScale = new float3(
                raw[sBase]     / 16f - 10f,
                raw[sBase + 1] / 16f - 10f,
                raw[sBase + 2] / 16f - 10f
            );
            s.scale = GaussianUtils.LinearScale(logScale);

            int rBase = rotOff + i * rotationBytes;
            float4 q;
            if (version == 3)
            {
                uint packed = BitConverter.ToUInt32(raw, rBase);
                int largest = (int)(packed >> 30);
                q = new float4(0f);
                float sum = 0f;
                // SPZ stores sign + 9-bit magnitude, highest component first.
                for (int c = 3; c >= 0; --c)
                {
                    if (c == largest) continue;
                    float value = (packed & 511u) * (0.7071067811865475f / 511f);
                    if ((packed & 512u) != 0) value = -value;
                    q[c] = value;
                    sum += value * value;
                    packed >>= 10;
                }
                q[largest] = math.sqrt(math.max(0f, 1f - sum));
                q = math.normalize(q);
            }
            else
            {
                float3 xyz = new float3(raw[rBase], raw[rBase + 1], raw[rBase + 2]) / 127.5f - 1f;
                q = math.normalize(new float4(xyz, math.sqrt(math.max(0f, 1f - math.dot(xyz, xyz)))));
            }
            q = GaussianUtils.MirrorRotationX(q);
            s.rot = GaussianUtils.PackSmallest3Rotation(q);

            // SH coefficients
            if (shCoeffs > 0)
            {
                s.sh = new float3[15];
                int shBase = shOff + i * 3 * shCoeffs;
                for (int j = 0; j < shCoeffs && j < 15; j++)
                {
                    int b = shBase + j * 3;
                    s.sh[j] = GaussianUtils.MirrorSHCoefficientX(j, new float3(
                        (raw[b]     - 128f) / 128f,
                        (raw[b + 1] - 128f) / 128f,
                        (raw[b + 2] - 128f) / 128f
                    ));
                }
            }
        }

        return splats;
    }

    static void ReadSpzExactly(Stream stream, byte[] buffer, int offset, int count)
    {
        while (count > 0)
        {
            int read = stream.Read(buffer, offset, count);
            if (read <= 0) throw new InvalidDataException("Truncated SPZ payload");
            offset += read;
            count -= read;
        }
    }

    static int SignExtend24(int v)
    {
        return (v & 0x800000) != 0 ? v | unchecked((int)0xFF000000) : v;
    }

    // ── Morton Reorder ────────────────────────────────────────────────────────

    // Sample evenly across the Morton-ordered cloud; keep render bounds unchanged.
    static float3 ComputeViewCenter(SplatData[] splats, float3 bMin, float3 bMax)
    {
        int count = Math.Min(8192, splats.Length);
        if (count < 100) return bMin * 0.5f + bMax * 0.5f;
        var values = new float[count];
        float3 center = default;
        int trim = count / 100;
        for (int axis = 0; axis < 3; axis++)
        {
            for (int i = 0; i < count; i++)
            {
                int index = (int)(((2L * i + 1) * splats.Length) / (2L * count));
                values[i] = splats[index].pos[axis];
            }
            Array.Sort(values);
            center[axis] = values[trim] * 0.5f + values[count - 1 - trim] * 0.5f;
        }
        return center;
    }

    static void MortonReorder(SplatData[] splats, out float3 bMin, out float3 bMax)
    {
        MortonReorderCore(splats, false, out bMin, out bMax, out _);
    }

    static void MortonReorderCore(SplatData[] splats, bool capture, out float3 bMin, out float3 bMax, out int[] packedToSource)
    {
        // Compute bounds while building Morton keys (folds two O(N) passes into one)
        bMin = float.PositiveInfinity;
        bMax = float.NegativeInfinity;
        var keys = new ulong[splats.Length];
        var indices = new int[splats.Length];
        for (int i = 0; i < splats.Length; i++)
        {
            // Validate decoded attributes before computing spatial keys or packing GPU data.
            ref SplatData splat = ref splats[i];
            float3 p = splat.pos;
            if (!math.all(math.isfinite(p)) ||
                !math.all(math.isfinite(splat.dc0)) ||
                !math.all(math.isfinite(splat.scale)) ||
                math.any(splat.scale < 0f) ||
                !math.all(math.isfinite(splat.rot)) ||
                !math.isfinite(splat.opacity) || splat.opacity < 0f || splat.opacity > 1f)
                throw new InvalidDataException($"Invalid decoded Gaussian attributes at index {i}");
            if (splat.sh != null)
            {
                if (splat.sh.Length != 15)
                    throw new InvalidDataException($"Invalid SH coefficient count at Gaussian {i}");
                for (int j = 0; j < splat.sh.Length; j++)
                    if (!math.all(math.isfinite(splat.sh[j])))
                        throw new InvalidDataException($"Non-finite SH coefficient {j} at Gaussian {i}");
            }
            bMin = math.min(bMin, p);
            bMax = math.max(bMax, p);
            indices[i] = i;
        }

        if (splats.Length == 0 || !math.all(math.isfinite(bMax - bMin)))
            throw new InvalidDataException("Empty Gaussian cloud or non-finite spatial extent");
        float3 inv = 1f / math.max(bMax - bMin, 1e-10f);
        float kScaler = (1 << 21) - 1;
        for (int i = 0; i < splats.Length; i++)
        {
            float3 norm = (splats[i].pos - bMin) * inv * kScaler;
            uint3 ipos = (uint3)math.clamp(norm, 0, kScaler);
            keys[i] = GaussianUtils.MortonEncode3(ipos);
        }

        Array.Sort(keys, indices);
        // Save the actual permutation, including any tie ordering, before cycles erase it.
        packedToSource = capture ? (int[])indices.Clone() : null;

        // Sorted indices map destination to source. Follow each cycle in that
        // direction, keeping the complete splat together and using one temporary.
        for (int i = 0; i < splats.Length; i++)
        {
            if (indices[i] == i) continue;
            SplatData saved = splats[i];
            int current = i;
            while (indices[current] != i)
            {
                int next = indices[current];
                splats[current] = splats[next];
                indices[current] = current;
                current = next;
            }
            splats[current] = saved;
            indices[current] = current;
        }
    }

    // ── Data Packing (Float32 / VeryHigh quality) ─────────────────────────────
    // Uses Buffer.BlockCopy for bulk float→byte conversion to avoid
    // per-field BitConverter.GetBytes allocations (was ~13M allocs per file).

    [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Explicit)]
    struct FloatUintUnion
    {
        [System.Runtime.InteropServices.FieldOffset(0)] public float f;
        [System.Runtime.InteropServices.FieldOffset(0)] public uint u;
    }

    static byte[] PackPositions(SplatData[] splats)
    {
        int n = splats.Length;
        var buf = new float[n * 3];
        for (int i = 0; i < n; i++)
        {
            int o = i * 3;
            buf[o]     = splats[i].pos.x;
            buf[o + 1] = splats[i].pos.y;
            buf[o + 2] = splats[i].pos.z;
        }
        var data = new byte[n * 12];
        Buffer.BlockCopy(buf, 0, data, 0, data.Length);
        return data;
    }

    static byte[] PackOther(SplatData[] splats)
    {
        int n = splats.Length;
        // Layout per splat: uint32 rotation + float32×3 scale = 4 × uint32 = 16 bytes
        var buf = new uint[n * 4];
        FloatUintUnion fu;
        fu.u = 0;
        for (int i = 0; i < n; i++)
        {
            int o = i * 4;
            float4 r = splats[i].rot;
            buf[o] = (uint)(r.x * 1023.5f) |
                     ((uint)(r.y * 1023.5f) << 10) |
                     ((uint)(r.z * 1023.5f) << 20) |
                     ((uint)(r.w * 3.5f) << 30);
            fu.f = splats[i].scale.x; buf[o + 1] = fu.u;
            fu.f = splats[i].scale.y; buf[o + 2] = fu.u;
            fu.f = splats[i].scale.z; buf[o + 3] = fu.u;
        }
        var data = new byte[n * 16];
        Buffer.BlockCopy(buf, 0, data, 0, data.Length);
        return data;
    }

    static byte[] PackColor(SplatData[] splats)
    {
        var (width, height) = GaussianSplatAsset.CalcTextureSize(splats.Length);
        int pixelCount = width * height;
        var buf = new float[pixelCount * 4];
        for (int i = 0; i < splats.Length; i++)
        {
            int texIdx = SplatIndexToTextureIndex((uint)i);
            int o = texIdx * 4;
            buf[o]     = splats[i].dc0.x;
            buf[o + 1] = splats[i].dc0.y;
            buf[o + 2] = splats[i].dc0.z;
            buf[o + 3] = splats[i].opacity;
        }
        var data = new byte[pixelCount * 16];
        Buffer.BlockCopy(buf, 0, data, 0, data.Length);
        return data;
    }

    static byte[] PackSH(SplatData[] splats)
    {
        // SHTableItemFloat32: 15×float3 + float3 padding = 48 floats = 192 bytes
        const int floatsPerItem = 48;
        var buf = new float[splats.Length * floatsPerItem];
        for (int i = 0; i < splats.Length; i++)
        {
            if (splats[i].sh == null) continue;
            int baseOff = i * floatsPerItem;
            for (int band = 0; band < 15; band++)
            {
                int o = baseOff + band * 3;
                buf[o]     = splats[i].sh[band].x;
                buf[o + 1] = splats[i].sh[band].y;
                buf[o + 2] = splats[i].sh[band].z;
            }
        }
        var data = new byte[splats.Length * floatsPerItem * 4];
        Buffer.BlockCopy(buf, 0, data, 0, data.Length);
        return data;
    }

    // ── Morton texture tiling (matches GaussianSplatAssetCreator) ─────────────

    static int SplatIndexToTextureIndex(uint idx)
    {
        uint2 xy = GaussianUtils.DecodeMorton2D_16x16(idx & 0xFF);
        uint width = GaussianSplatAsset.kTextureWidth / 16;
        idx >>= 8;
        uint x = (idx % width) * 16 + xy.x;
        uint y = (idx / width) * 16 + xy.y;
        return (int)(y * GaussianSplatAsset.kTextureWidth + x);
    }
}
