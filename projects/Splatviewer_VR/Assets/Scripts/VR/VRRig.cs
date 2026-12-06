// SPDX-License-Identifier: MIT
using System.Collections.Generic;
using GaussianSplatting.Runtime;
using UnityEngine;
using UnityEngine.XR;

/// <summary>
/// Manages the XR camera rig for Gaussian Splatting VR viewing.
///
/// Hierarchy:
///   XROrigin [this script + VRLocomotion]
///     └── CameraOffset
///           └── Main Camera  (tag: MainCamera)
///
/// Works with Quest 3 (Meta Link / Air Link) and Virtual Desktop (SteamVR OpenXR runtime).
/// Requires: XR Plug-in Management + OpenXR provider enabled in Project Settings.
/// </summary>
public class VRRig : MonoBehaviour
{
    [Header("Rig References")]
    [Tooltip("Child GameObject that provides the camera height offset. Should be named 'Camera Offset'.")]
    public Transform cameraOffset;

    [Tooltip("The Main Camera inside the rig (child of Camera Offset).")]
    public Camera xrCamera;

    [Header("Standing Height")]
    [Tooltip("Eye height in meters used when the XR runtime does not provide floor-level tracking.")]
    public float eyeHeight = 1.65f;

    [Header("Spawn Point")]
    [Tooltip("Optional: assign an empty GameObject in the scene to define the VR starting position and heading. " +
             "XROrigin will be placed at this Transform on startup so the camera appears at exactly that viewpoint. " +
             "Leave empty to keep XROrigin's current scene position.")]
    public Transform spawnPoint;

    // ── Lifecycle ─────────────────────────────────────────────────────────────

    void Awake()
    {
        AutoResolveReferences();
        ApplySpawnPoint();
        ApplyCameraOffset();
        ApplyNearClip();
        var hands = GetComponent<XRTrackedHandProxies>();
        if (hands == null) hands = gameObject.AddComponent<XRTrackedHandProxies>();
        if (hands.trackingOrigin == null) hands.trackingOrigin = cameraOffset != null ? cameraOffset : transform;
    }

    void OnEnable()
    {
        InputDevices.deviceConnected    += OnDeviceConnected;
        InputDevices.deviceDisconnected += OnDeviceDisconnected;
    }

    void OnDisable()
    {
        InputDevices.deviceConnected    -= OnDeviceConnected;
        InputDevices.deviceDisconnected -= OnDeviceDisconnected;
    }

    // ── Public ────────────────────────────────────────────────────────────────

    /// <summary>True when an XR device (HMD) is active and tracking.</summary>
    public bool IsVRActive => XRSettings.isDeviceActive;

    static readonly List<InputDevice> s_devices = new(2);

    /// <summary>World-space position of the HMD (or main camera position as fallback).</summary>
    public Vector3 HeadPosition
    {
        get
        {
            s_devices.Clear();
            InputDevices.GetDevicesAtXRNode(XRNode.Head, s_devices);
            if (s_devices.Count > 0 && s_devices[0].TryGetFeatureValue(CommonUsages.devicePosition, out Vector3 pos))
                return transform.TransformPoint(pos);
            return xrCamera != null ? xrCamera.transform.position : transform.position;
        }
    }

    // ── Private ───────────────────────────────────────────────────────────────

    void AutoResolveReferences()
    {
        if (cameraOffset == null)
        {
            cameraOffset = transform.Find("Camera Offset");
            if (cameraOffset == null)
                cameraOffset = transform.Find("CameraOffset");
        }

        if (xrCamera == null)
            xrCamera = GetComponentInChildren<Camera>();
    }

    void ApplySpawnPoint()
    {
        // Default target is world origin — SHARP splats always place the scene so the
        // capture camera is at (0,0,0), matching splatapult's identity default view.
        Vector3 targetPos = GetSpawnEyePosition();
        float yaw = spawnPoint != null ? spawnPoint.eulerAngles.y : 0f;

        // Place the XROrigin floor so the camera eye ends up at targetPos.
        transform.position = targetPos - Vector3.up * eyeHeight;
        transform.rotation = Quaternion.Euler(0f, yaw, 0f);
    }

    /// <summary>Resets the rig to its spawn point position and heading.</summary>
    public void ResetToSpawnPoint(GaussianSplatRenderer renderer = null)
    {
        ApplySpawnPoint();
        var locomotion = GetComponent<VRLocomotion>();
        if (locomotion != null)
            locomotion.ResetDesktopLook();

        AlignToRenderer(renderer);
    }

    Vector3 GetSpawnEyePosition()
    {
        return spawnPoint != null ? spawnPoint.position : Vector3.zero;
    }

    void AlignToRenderer(GaussianSplatRenderer renderer)
    {
        if (renderer == null || renderer.m_Asset == null)
            return;

        Vector3 boundsCenterLocal = renderer.m_Asset.hasRuntimeViewCenter
            ? renderer.m_Asset.runtimeViewCenter
            : renderer.m_Asset.boundsMin * 0.5f + renderer.m_Asset.boundsMax * 0.5f;
        Vector3 boundsCenterWorld = renderer.transform.TransformPoint(boundsCenterLocal);
        // Align the actual tracked head, not just the rig's nominal forward.
        // Rotate around the eye so room-scale offsets do not move the viewpoint.
        Transform head = xrCamera != null ? xrCamera.transform : transform;
        Vector3 pivot = head.position;
        Vector3 lookDirection = Vector3.ProjectOnPlane(boundsCenterWorld - pivot, Vector3.up);
        Vector3 currentForward = Vector3.ProjectOnPlane(head.forward, Vector3.up);
        float targetLength = lookDirection.sqrMagnitude;
        float forwardLength = currentForward.sqrMagnitude;
        if (targetLength < 0.0001f || forwardLength < 0.0001f ||
            float.IsNaN(targetLength) || float.IsInfinity(targetLength) ||
            float.IsNaN(forwardLength) || float.IsInfinity(forwardLength))
            return;

        float yaw = Vector3.SignedAngle(currentForward, lookDirection, Vector3.up);
        transform.RotateAround(pivot, Vector3.up, yaw);
    }

    void ApplyNearClip()
    {
        if (xrCamera != null)
            xrCamera.nearClipPlane = 0.01f;
    }

    void LateUpdate()
    {
        // Re-enforce near clip — some XR runtimes reset it each frame
        if (xrCamera != null && xrCamera.nearClipPlane != 0.01f)
            xrCamera.nearClipPlane = 0.01f;
    }

    void ApplyCameraOffset()
    {
        // Only apply a manual eye-height offset when the XR runtime uses seated/stationary
        // tracking. When using floor-level tracking (Quest 3 default) the runtime already
        // positions the camera at the correct height.
        //
        // We set it anyway at startup; if the runtime overrides it that's fine.
        if (cameraOffset != null)
            cameraOffset.localPosition = new Vector3(0f, eyeHeight, 0f);
    }

    void OnDeviceConnected(InputDevice device)
    {
        if ((device.characteristics & InputDeviceCharacteristics.HeadMounted) != 0)
            Debug.Log($"[VRRig] HMD connected: {device.name}");
        if ((device.characteristics & InputDeviceCharacteristics.Controller) != 0)
            Debug.Log($"[VRRig] Controller connected: {device.name}");
    }

    void OnDeviceDisconnected(InputDevice device)
    {
        if ((device.characteristics & InputDeviceCharacteristics.HeadMounted) != 0)
            Debug.LogWarning($"[VRRig] HMD disconnected: {device.name}");
    }
}
