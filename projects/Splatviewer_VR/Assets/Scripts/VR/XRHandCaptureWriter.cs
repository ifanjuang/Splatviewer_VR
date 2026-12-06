// SPDX-License-Identifier: MIT
using System;
using System.Globalization;
using System.IO;
using System.Text;
using UnityEngine;
using UnityEngine.XR.Hands;

/// <summary>Opt-in local diagnostic capture, never enabled by default.
/// The runtime does not necessarily reveal whether joint data is optical.</summary>
public sealed class XRHandCaptureWriter : IDisposable
{
    readonly StreamWriter writer;
    readonly StringBuilder line = new(8192);
    long seq, lastNs = -1, epoch;
    bool closed;
    public string PathName { get; }

    public XRHandCaptureWriter(string path)
    {
        PathName = path;
        writer = new StreamWriter(new FileStream(path,FileMode.CreateNew,FileAccess.Write,FileShare.Read),
                                  new UTF8Encoding(false));
        writer.NewLine = "\n";
        writer.WriteLine("{\"schema\":\"gs.xr_hand_capture.v1\",\"space\":\"capture_world\",\"basis\":\"right_handed_y_up\",\"units\":\"m\"}");
        writer.Flush();
    }

    public void MarkDiscontinuity() => epoch++;

    static bool Finite(float v) => !float.IsNaN(v) && !float.IsInfinity(v);
    void Number(float v) => line.Append(v.ToString("R",CultureInfo.InvariantCulture));

    void Hand(XRHand hand, bool updated, XRHandJointID[] joints, Transform origin)
    {
        if (!updated || !hand.isTracked || origin == null ||
            (origin.lossyScale-Vector3.one).sqrMagnitude>1e-6f)
        {
            line.Append("null");
            return;
        }
        line.Append("{\"source\":\"runtime_unclassified\",\"joints\":[");
        for (int i=0;i<joints.Length;++i)
        {
            if (i>0) line.Append(',');
            var joint=hand.GetJoint(joints[i]);
            if (!joint.TryGetPose(out Pose pose))
            {
                line.Append("null"); continue;
            }
            Vector3 p=origin.TransformPoint(pose.position);
            if (!Finite(p.x)||!Finite(p.y)||!Finite(p.z))
            {
                line.Append("null"); continue;
            }
            // Unity +Z forward (LH) -> canonical -Z forward (RH).
            // Rotation transforms as S*R*S with S=diag(1,1,-1).
            Quaternion q=origin.rotation*pose.rotation;
            float norm=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
            line.Append("{\"p\":["); Number(p.x);line.Append(',');Number(p.y);line.Append(',');Number(-p.z);
            line.Append("],\"q\":");
            if (Finite(norm)&&norm>1e-8f)
            {
                float inv=1/Mathf.Sqrt(norm);
                line.Append('[');Number(-q.x*inv);line.Append(',');Number(-q.y*inv);
                line.Append(',');Number(q.z*inv);line.Append(',');Number(q.w*inv);line.Append(']');
            }
            else line.Append("null");
            line.Append(",\"r\":");
            if (joint.TryGetRadius(out float r)&&Finite(r)&&r>0&&r<=.05f) Number(r);
            else line.Append("null");
            line.Append('}');
        }
        line.Append("]}");
    }

    bool Begin(double seconds)
    {
        if (closed || double.IsNaN(seconds)||double.IsInfinity(seconds)||seconds<0) return false;
        long ns=(long)Math.Round(seconds*1e9);
        if (ns<=lastNs) return false;
        line.Clear();
        line.Append("{\"seq\":").Append(seq.ToString(CultureInfo.InvariantCulture))
            .Append(",\"time_ns\":").Append(ns.ToString(CultureInfo.InvariantCulture))
            .Append(",\"epoch\":").Append(epoch.ToString(CultureInfo.InvariantCulture))
            .Append(",\"left\":");
        lastNs=ns;
        return true;
    }

    void Finish()
    {
        line.Append('}');
        writer.WriteLine(line.ToString());
        seq++;
        if (seq%60==0) writer.Flush();
    }

    public void Record(double seconds,XRHandSubsystem source,
        XRHandSubsystem.UpdateSuccessFlags flags,XRHandJointID[] joints,Transform origin)
    {
        if (joints.Length!=26) throw new ArgumentException("Expected 26 canonical joints");
        if (!Begin(seconds)) return;
        Hand(source.leftHand,(flags&XRHandSubsystem.UpdateSuccessFlags.LeftHandJoints)!=0,joints,origin);
        line.Append(",\"right\":");
        Hand(source.rightHand,(flags&XRHandSubsystem.UpdateSuccessFlags.RightHandJoints)!=0,joints,origin);
        Finish();
    }

    public void RecordLoss(double seconds)
    {
        if (!Begin(seconds)) return;
        line.Append("null,\"right\":null");
        Finish();
    }

    public void Dispose()
    {
        if (closed) return;
        closed=true;
        writer.Dispose();
    }
}
