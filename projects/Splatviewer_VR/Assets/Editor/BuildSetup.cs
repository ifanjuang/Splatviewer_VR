using System.IO;
using System.Linq;
using UnityEditor;
using UnityEditor.Build;
using UnityEditor.Build.Reporting;
using UnityEditor.SceneManagement;
using UnityEditor.XR.Management;
using UnityEngine;

[InitializeOnLoad]
public static class BuildSetup
{
    const string ScenePath = "Assets/GSTestScene.unity";

    static BuildSetup()
    {
        var scenes = EditorBuildSettings.scenes;

        foreach (var s in scenes)
        {
            if (s.path == ScenePath)
                return; // already added
        }

        var list = new System.Collections.Generic.List<EditorBuildSettingsScene>(scenes);
        list.Add(new EditorBuildSettingsScene(ScenePath, true));
        EditorBuildSettings.scenes = list.ToArray();
        Debug.Log($"[BuildSetup] Added '{ScenePath}' to Build Settings scenes.");
    }

    [MenuItem("Tools/Splatviewer/Build Windows Release")]
    public static void BuildWindowsReleaseMenu()
    {
        BuildWindowsRelease();
    }

    public static void BuildWindowsRelease()
    {
        BuildWindowsPlayer(true);
    }

    [MenuItem("Tools/Splatviewer/Build Windows Desktop Release")]
    public static void BuildWindowsDesktopRelease()
    {
        BuildWindowsPlayer(false);
    }

    static void BuildWindowsPlayer(bool enableXR)
    {
        EnsureLatestProjectContent();

        // Unity XR Management 4.5.4: the startup switch is serialized into the
        // standalone player. Use the same scene/renderer; keep separate outputs.
        var settings = XRGeneralSettingsPerBuildTarget.XRGeneralSettingsForBuildTarget(BuildTargetGroup.Standalone);
        if (settings == null || settings.Manager == null)
            throw new BuildFailedException("Standalone XR Management settings are missing.");
        if (enableXR && settings.Manager.activeLoaders.Count == 0)
            throw new BuildFailedException("No standalone XR loader configured.");

        bool previousStartup = settings.InitManagerOnStart;
        string projectRoot = Path.GetFullPath(Path.Combine(Application.dataPath, ".."));
        string outputFolder = Path.Combine(projectRoot, enableXR ? "Builds" : "BuildsDesktop");
        string exeName = enableXR ? "SplatViewer_VR.exe" : "SplatViewer_Desktop.exe";
        try
        {
            settings.InitManagerOnStart = enableXR;
            EditorUtility.SetDirty(settings);
            AssetDatabase.SaveAssets();

            RecreateDirectory(outputFolder);
            string exePath = Path.Combine(outputFolder, exeName);
            string[] scenes = EditorBuildSettings.scenes.Where(scene => scene.enabled).Select(scene => scene.path).ToArray();
            if (scenes.Length == 0)
                scenes = new[] { ScenePath };

            var options = new BuildPlayerOptions
            {
                scenes = scenes,
                locationPathName = exePath,
                target = BuildTarget.StandaloneWindows64,
                options = BuildOptions.None,
            };
            BuildReport report = BuildPipeline.BuildPlayer(options);
            if (report.summary.result != BuildResult.Succeeded)
                throw new BuildFailedException($"Windows release build failed: {report.summary.result}");

            // Only the VR build keeps the existing Windows file-association tools.
            if (enableXR) CopyAssociationHelpers(projectRoot, outputFolder);
            string mode = enableXR ? "vr" : "desktop";
            string marker = $"{{\"schema\":1,\"mode\":\"{mode}\",\"xr_init_on_start\":{(enableXR ? "true" : "false")},\"executable\":\"{exeName}\"}}";
            File.WriteAllText(Path.Combine(outputFolder, "stablesplat-viewer-mode.json"), marker);
            Debug.Log($"[BuildSetup] Windows {mode} build completed: {exePath}");
        }
        finally
        {
            // Never leave the editor/project in Desktop mode after a build.
            settings.InitManagerOnStart = previousStartup;
            EditorUtility.SetDirty(settings);
            AssetDatabase.SaveAssets();
        }
    }

    static void EnsureLatestProjectContent()
    {
        EditorSceneManager.SaveOpenScenes();
        AssetDatabase.SaveAssets();
        AssetDatabase.Refresh(ImportAssetOptions.ForceSynchronousImport | ImportAssetOptions.ForceUpdate);
    }

    static void RecreateDirectory(string path)
    {
        if (Directory.Exists(path))
            Directory.Delete(path, true);

        Directory.CreateDirectory(path);
    }

    static void CopyAssociationHelpers(string projectRoot, string outputFolder)
    {
        string repoRoot = Path.GetFullPath(Path.Combine(projectRoot, "..", ".."));
        string toolsFolder = Path.Combine(repoRoot, "tools");

        string[] helperFiles =
        {
            "Register-SplatviewerFileAssociations.ps1",
            "Register-SplatviewerFileAssociations.cmd",
        };

        foreach (string helperFile in helperFiles)
        {
            string sourcePath = Path.Combine(toolsFolder, helperFile);
            if (!File.Exists(sourcePath))
                continue;

            string destinationPath = Path.Combine(outputFolder, helperFile);
            File.Copy(sourcePath, destinationPath, true);
        }
    }
}
