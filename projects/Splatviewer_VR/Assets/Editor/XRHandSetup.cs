using UnityEditor;
using UnityEngine;
using UnityEngine.XR.Hands.OpenXR;
using UnityEngine.XR.OpenXR;

public static class XRHandSetup
{
    [MenuItem("Tools/Splatviewer/Enable Windows Hand Tracking")]
    public static void EnableWindowsHandTracking()
    {
        var settings=OpenXRSettings.GetSettingsForBuildTargetGroup(BuildTargetGroup.Standalone);
        var feature=settings!=null?settings.GetFeature<HandTracking>():null;
        if (feature==null)
        {
            Debug.LogError("Hand Tracking Subsystem feature not found. Check OpenXR and XR Hands package resolution.");
            return;
        }
        feature.enabled=true;
        EditorUtility.SetDirty(feature);
        EditorUtility.SetDirty(settings);
        AssetDatabase.SaveAssets();
        Debug.Log("Enabled OpenXR Hand Tracking Subsystem for Standalone. Runtime support must still be verified.");
    }
}
