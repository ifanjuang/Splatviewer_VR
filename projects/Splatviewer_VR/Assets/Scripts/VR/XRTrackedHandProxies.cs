// SPDX-License-Identifier: MIT
using System.Collections.Generic;
using UnityEngine;
using UnityEngine.XR.Hands;

/// <summary>Tracked hand geometry and diagnostic visuals; no collision response yet.</summary>
public sealed class XRTrackedHandProxies : MonoBehaviour
{
    public struct Capsule
    {
        public int Id;
        public Vector3 A, B;
        public float Radius;
    }

    static readonly XRHandJointID[] Joints = {
        XRHandJointID.Palm, XRHandJointID.Wrist,
        XRHandJointID.ThumbMetacarpal, XRHandJointID.ThumbProximal, XRHandJointID.ThumbDistal, XRHandJointID.ThumbTip,
        XRHandJointID.IndexMetacarpal, XRHandJointID.IndexProximal, XRHandJointID.IndexIntermediate, XRHandJointID.IndexDistal, XRHandJointID.IndexTip,
        XRHandJointID.MiddleMetacarpal, XRHandJointID.MiddleProximal, XRHandJointID.MiddleIntermediate, XRHandJointID.MiddleDistal, XRHandJointID.MiddleTip,
        XRHandJointID.RingMetacarpal, XRHandJointID.RingProximal, XRHandJointID.RingIntermediate, XRHandJointID.RingDistal, XRHandJointID.RingTip,
        XRHandJointID.LittleMetacarpal, XRHandJointID.LittleProximal, XRHandJointID.LittleIntermediate, XRHandJointID.LittleDistal, XRHandJointID.LittleTip
    };
    static readonly int[,] Segments = {
        {1,2},{2,3},{3,4},{4,5},
        {1,6},{6,7},{7,8},{8,9},{9,10},
        {1,11},{11,12},{12,13},{13,14},{14,15},
        {1,16},{16,17},{17,18},{18,19},{19,20},
        {1,21},{21,22},{22,23},{23,24},{24,25},
        {0,1},{0,7},{0,12},{0,17},{0,22},{7,12},{12,17},{17,22}
    };
    static readonly int[] Tips = {5,10,15,20,25};
    readonly List<XRHandSubsystem> subsystems = new();
    readonly List<Capsule> left = new(), right = new();
    readonly Vector3[] positions = new Vector3[26];
    readonly float[] radii = new float[26];
    readonly bool[] valid = new bool[26];
    readonly Dictionary<int, GameObject> visuals = new();
    readonly HashSet<int> visibleIds = new();
    XRHandSubsystem subsystem;
    double lastUpdate = double.NegativeInfinity;
    XRHandCaptureWriter capture;
    bool lossRecorded;
    bool hasCaptureOrigin;
    Vector3 captureOriginPosition;
    Quaternion captureOriginRotation;
    public Transform trackingOrigin;
    public bool captureOnStart = false;

    void Start()
    {
        if (captureOnStart) StartCapture();
    }

    [ContextMenu("Start local hand capture")]
    public void StartCapture()
    {
        if (!Application.isPlaying || capture != null) return;
        try
        {
            string path=System.IO.Path.Combine(Application.persistentDataPath,
                "xr-hands-"+System.Guid.NewGuid().ToString("N")+".jsonl");
            capture=new XRHandCaptureWriter(path);
            hasCaptureOrigin=false; lossRecorded=false;
            Debug.Log("[XR Hands] Local capture: "+path);
        }
        catch (System.Exception e) { Debug.LogWarning("[XR Hands] Capture could not start: "+e.Message); }
    }

    public void MarkCaptureDiscontinuity()
    {
        capture?.MarkDiscontinuity();
        hasCaptureOrigin=false;
    }

    [ContextMenu("Stop local hand capture")]
    public void StopCapture()
    {
        var c=capture; capture=null;
        if (c==null) return;
        try { c.Dispose(); }
        catch (System.Exception e) { Debug.LogWarning("[XR Hands] Capture close failed: "+e.Message); }
    }

    void RecordLoss()
    {
        if (capture==null || lossRecorded) return;
        try
        {
            capture.MarkDiscontinuity();
            capture.RecordLoss(Time.realtimeSinceStartupAsDouble);
            lossRecorded=true;
            hasCaptureOrigin=false;
        }
        catch (System.Exception e)
        { Debug.LogWarning("[XR Hands] Capture failed: "+e.Message); StopCapture(); }
    }

    void RecordHands(XRHandSubsystem source, XRHandSubsystem.UpdateSuccessFlags flags)
    {
        if (capture==null) return;
        try
        {
            if (trackingOrigin!=null)
            {
                var p=trackingOrigin.position;
                var q=trackingOrigin.rotation;
                // Conservative discontinuity gate. Call MarkCaptureDiscontinuity
                // explicitly for teleport, recenter or asset placement changes.
                if (hasCaptureOrigin && (Vector3.Distance(p,captureOriginPosition)>.08f ||
                    Quaternion.Angle(q,captureOriginRotation)>20f))
                    capture.MarkDiscontinuity();
                captureOriginPosition=p; captureOriginRotation=q; hasCaptureOrigin=true;
            }
            capture.Record(lastUpdate,source,flags,Joints,trackingOrigin);
            lossRecorded=false;
        }
        catch (System.Exception e)
        { Debug.LogWarning("[XR Hands] Capture failed: "+e.Message); StopCapture(); }
    }
    public bool showProxies = true;
    public IReadOnlyList<Capsule> Left => left;
    public IReadOnlyList<Capsule> Right => right;
    public bool LeftPinched {get; private set;}
    public bool RightPinched {get; private set;}

    void Update()
    {
        if (subsystem == null || !subsystem.running)
        {
            Detach();
            subsystems.Clear();
            SubsystemManager.GetSubsystems(subsystems);
            foreach (var candidate in subsystems)
                if (candidate.running)
                {
                    subsystem = candidate;
                    subsystem.updatedHands += OnHands;
                    break;
                }
        }
        if (Time.realtimeSinceStartupAsDouble - lastUpdate > .1) { Clear(); RecordLoss(); }
    }

    void OnHands(XRHandSubsystem source, XRHandSubsystem.UpdateSuccessFlags flags,
                 XRHandSubsystem.UpdateType type)
    {
        if (type != XRHandSubsystem.UpdateType.Dynamic) return;
        lastUpdate = Time.realtimeSinceStartupAsDouble;
        RecordHands(source,flags);
        LeftPinched = Sample(source.leftHand,
            (flags & XRHandSubsystem.UpdateSuccessFlags.LeftHandJoints) != 0,
            false,left,LeftPinched);
        RightPinched = Sample(source.rightHand,
            (flags & XRHandSubsystem.UpdateSuccessFlags.RightHandJoints) != 0,
            true,right,RightPinched);
    }

    static bool Finite(float v) => !float.IsNaN(v) && !float.IsInfinity(v);
    bool Sample(XRHand hand, bool updated, bool isRight, List<Capsule> output, bool pinched)
    {
        output.Clear();
        if (!updated || !hand.isTracked || trackingOrigin == null) return false;
        // Metric tracking space is required. Do not silently scale hand geometry.
        if ((trackingOrigin.lossyScale-Vector3.one).sqrMagnitude > 1e-6f) return false;
        for (int i=0; i<Joints.Length; ++i)
        {
            var j=hand.GetJoint(Joints[i]);
            valid[i]=false;
            if (!j.TryGetPose(out Pose pose) || !j.TryGetRadius(out float r)) continue;
            var p=trackingOrigin.TransformPoint(pose.position);
            if (!Finite(p.x)||!Finite(p.y)||!Finite(p.z)||!Finite(r)||r<=0||r>.05f) continue;
            positions[i]=p; radii[i]=r; valid[i]=true;
        }
        if (!valid[0] || !valid[1]) return false;
        int offset=isRight?100:0;
        for (int i=0; i<Segments.GetLength(0); ++i)
        {
            int a=Segments[i,0], b=Segments[i,1];
            if (!valid[a]||!valid[b]) continue;
            float length=Vector3.Distance(positions[a],positions[b]);
            if (length>1e-5f && length<=.18f)
                output.Add(new Capsule{Id=offset+i,A=positions[a],B=positions[b],Radius=Mathf.Max(radii[a],radii[b])});
        }
        for (int i=0; i<Tips.Length; ++i)
        {
            int j=Tips[i];
            if (valid[j] && Vector3.Distance(positions[j],positions[1])<=.30f)
                output.Add(new Capsule{Id=offset+Segments.GetLength(0)+i,A=positions[j],B=positions[j],Radius=radii[j]});
        }
        if (!valid[5]||!valid[10]||Vector3.Distance(positions[5],positions[1])>.30f||
            Vector3.Distance(positions[10],positions[1])>.30f) return false;
        float gap=Vector3.Distance(positions[5],positions[10])-radii[5]-radii[10];
        return pinched?gap<.012f:gap<=.004f;
    }

    void LateUpdate()
    {
        visibleIds.Clear();
        if (showProxies) { Draw(left); Draw(right); }
        foreach (var pair in visuals)
            if (!visibleIds.Contains(pair.Key) && pair.Value.activeSelf) pair.Value.SetActive(false);
    }

    void Draw(List<Capsule> data)
    {
        foreach (var c in data)
        {
            if (!visuals.TryGetValue(c.Id,out var obj))
            {
                obj=GameObject.CreatePrimitive(PrimitiveType.Capsule);
                obj.name="XRHandProxy_"+c.Id;
                var collider=obj.GetComponent<Collider>();
                collider.enabled=false;
                Destroy(collider);
                visuals.Add(c.Id,obj);
            }
            Vector3 d=c.B-c.A;
            obj.transform.SetPositionAndRotation((c.A+c.B)*.5f,
                d.sqrMagnitude>1e-10f?Quaternion.FromToRotation(Vector3.up,d.normalized):Quaternion.identity);
            obj.transform.localScale=new Vector3(2*c.Radius,d.magnitude*.5f+c.Radius,2*c.Radius);
            visibleIds.Add(c.Id);
            if (!obj.activeSelf) obj.SetActive(true);
        }
    }

    void Clear()
    {
        left.Clear(); right.Clear();
        LeftPinched=RightPinched=false;
        foreach (var pair in visuals) pair.Value.SetActive(false);
    }
    void Detach()
    {
        if (subsystem!=null) { subsystem.updatedHands-=OnHands; RecordLoss(); }
        subsystem=null; lastUpdate=double.NegativeInfinity; Clear();
    }
    void OnDisable() { Detach(); StopCapture(); }
    void OnDestroy()
    {
        Detach(); StopCapture();
        foreach (var pair in visuals) Destroy(pair.Value);
        visuals.Clear();
    }
}
