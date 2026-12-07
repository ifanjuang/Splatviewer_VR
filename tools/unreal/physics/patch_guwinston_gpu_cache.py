"""Opt-in reuse of immutable single-object static GPU buffers.

Pinned Guwinston source patch; requires async preparation. No shader or sort
modifications. Retained pooled references are not proof of physical VRAM
residency or GPU completion. Original multi-object merge remains untouched.
"""
import argparse
from pathlib import Path
from patch_guwinston_mapping import blob, replace_once

BASE=Path("Source/GaussianSplatting")
H=BASE/"Public/GaussianSplatViewExtension.h"
C=BASE/"Private/GaussianSplatViewExtension.cpp"
PIN={H:"3d96825bbd28674f5260673cb4c3ce178cbe7d1d",
     C:"635d9f0d7816d86a9134c7125aa3667f04da0e22"}
STREAMS=("PackedPosition","PackedColor","PackedRotation","PackedScale",
         "PackedSHData","SHCodebook","ChunkPositionMin","ChunkPositionMax","ObjectIndex")
COUNTS=("TotalSplats","TotalChunks","TotalSHCodebookEntries","TotalSHWords")
OFFSETS=("SplatOffsets","ChunkOffsets","SHCodebookOffsets","SHWordOffsets")

def transform(sources):
    h,c=sources[H],sources[C]
    members="".join("        TRefCountPtr<FRDGPooledBuffer> "+n+";\n" for n in STREAMS)
    members+="".join("        int32 "+n+"=0;\n" for n in COUNTS)
    block="""
    // Lab cache is accessed on the render thread only. Weak CPU identity
    // neither resurrects evicted RAM payloads nor retains source actors.
    struct FLabStaticSnapshot
    {
        TWeakPtr<FGaussianSplatCompressedData> Payload;
        bool bSH=false;
        uint64 Bytes=0;
"""+members+"""    };
    TArray<FLabStaticSnapshot> LabStaticLRU;
    void PruneLabStaticCache(uint64 Limit);
    bool TryLabStaticCache(const TArray<const FGaussianSplatSceneProxy*>& Proxies, bool bSH);
    void RememberLabStaticCache(const TArray<const FGaussianSplatSceneProxy*>& Proxies, bool bSH);

"""
    h=replace_once(h,b"    /** Returns true if ValidProxies matches the current CachedProxySet and buffers are live. */",
                   block.encode()+b"    /** Returns true if ValidProxies matches the current CachedProxySet and buffers are live. */")
    c=replace_once(c,b'#include "GaussianSplatCVars.h"',b'''#include "GaussianSplatCVars.h"
#include "HAL/IConsoleManager.h"

static TAutoConsoleVariable<int32> CVarLabStaticCacheMiB(
    TEXT("gs.LabStaticCacheMiB"), 0,
    TEXT("Experimental retained static buffer budget in MiB (0 disables). Not a total VRAM cap."),
    ECVF_RenderThreadSafe);
static uint64 LabStaticCacheLimit()
{
    return uint64(FMath::Clamp(CVarLabStaticCacheMiB.GetValueOnRenderThread(),0,4096))*1024u*1024u;
}
''')
    helpers="""
void FGaussianSplatViewExtension::PruneLabStaticCache(uint64 Limit)
{
    check(IsInRenderingThread());
    LabStaticLRU.RemoveAll([](const FLabStaticSnapshot& E){return !E.Payload.IsValid();});
    uint64 Bytes=0;
    for (const auto& E:LabStaticLRU) Bytes+=E.Bytes;
    while (!LabStaticLRU.IsEmpty() && (Bytes>Limit || LabStaticLRU.Num()>8))
    {
        Bytes-=LabStaticLRU[0].Bytes;
        LabStaticLRU.RemoveAt(0);
    }
}

bool FGaussianSplatViewExtension::TryLabStaticCache(
    const TArray<const FGaussianSplatSceneProxy*>& Proxies,bool bSH)
{
    const uint64 Limit=LabStaticCacheLimit();
    PruneLabStaticCache(Limit);
    if (!Limit || Proxies.Num()!=1) return false;
    const auto& Data=Proxies[0]->CompressedCPUData;
    if (!Data || !Data->bLabImmutablePreparedPayload) return false;
    for (int32 I=0;I<LabStaticLRU.Num();++I)
    {
        auto& Entry=LabStaticLRU[I];
        if (Entry.Payload.Pin()!=Data || Entry.bSH!=bSH) continue;
        FLabStaticSnapshot E=MoveTemp(Entry);
        LabStaticLRU.RemoveAt(I);
"""+ "".join("        Static"+n+"Pooled=E."+n+";\n" for n in STREAMS)+ "".join("        Cached"+n+"=E."+n+";\n" for n in COUNTS)+ "".join("        Cached"+n+".Init(0u,1);\n" for n in OFFSETS)+"""        CachedProxySet=Proxies;
        bCachedEnableHigherOrderSH=bSH;
        LabStaticLRU.Add(MoveTemp(E));
        return true;
    }
    return false;
}

void FGaussianSplatViewExtension::RememberLabStaticCache(
    const TArray<const FGaussianSplatSceneProxy*>& Proxies,bool bSH)
{
    const uint64 Limit=LabStaticCacheLimit();
    if (!Limit || Proxies.Num()!=1) return;
    const auto& Data=Proxies[0]->CompressedCPUData;
    if (!Data || !Data->bLabImmutablePreparedPayload) return;
    // Logical buffer sizes from the pinned upload path, not physical allocation.
    const uint64 Bytes=22ull*CachedTotalSplats+32ull*CachedTotalChunks+
        4ull*CachedTotalSHWords+4ull*CachedTotalSHCodebookEntries;
    if (!Bytes || Bytes>Limit || !IsStaticCacheValid(Proxies)) return;
    FLabStaticSnapshot E;
    E.Payload=Data;
    E.bSH=bSH;
    E.Bytes=Bytes;
"""+ "".join("    E."+n+"=Static"+n+"Pooled;\n" for n in STREAMS)+ "".join("    E."+n+"=Cached"+n+";\n" for n in COUNTS)+"""    LabStaticLRU.Add(MoveTemp(E));
    PruneLabStaticCache(Limit);
}

"""
    c=replace_once(c,b"void FGaussianSplatViewExtension::RebuildStaticBuffers(",helpers.encode()+b"void FGaussianSplatViewExtension::RebuildStaticBuffers(")
    c=replace_once(c,b"    int32 TotalSplats = 0;\n    int32 TotalChunks = 0;",
        b"    if (TryLabStaticCache(ValidProxies,bEnableHigherOrderSH)) return;\n    int32 TotalSplats = 0;\n    int32 TotalChunks = 0;")
    c=replace_once(c,b"    CachedProxySet = ValidProxies;\n    bCachedEnableHigherOrderSH = bEnableHigherOrderSH;",
        b"    CachedProxySet = ValidProxies;\n    bCachedEnableHigherOrderSH = bEnableHigherOrderSH;\n    RememberLabStaticCache(ValidProxies,bEnableHigherOrderSH);")
    c=replace_once(c,b"    TRACE_CPUPROFILER_EVENT_SCOPE(GaussianSplat_PrePostProcessPass_CPU);",
        b"    TRACE_CPUPROFILER_EVENT_SCOPE(GaussianSplat_PrePostProcessPass_CPU);\n    PruneLabStaticCache(LabStaticCacheLimit());")
    return {H:h,C:c}


def apply(plugin):
    root=Path(plugin)
    marker=(root/BASE/"Public/GaussianSplatAsset.h").read_bytes()
    if b"#define SPLATVIEWER_GUWINSTON_ASYNC_PREPARATION 1" not in marker or b"bool bLabImmutablePreparedPayload=false;" not in marker:
        raise ValueError("Requires the immutable async preparation patch first")
    sources={}
    for rel,expected in PIN.items():
        raw=(root/rel).read_bytes()
        if blob(raw)!=expected:
            raise ValueError("Unexpected upstream view extension: "+str(rel))
        sources[rel]=raw.replace(b"\r\n",b"\n")
    patched=transform(sources)
    for rel,data in patched.items(): (root/rel).write_bytes(data)
    return {str(p):blob(data) for p,data in patched.items()}


if __name__=="__main__":
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("plugin")
    for path,sha in apply(p.parse_args().plugin).items(): print(path,sha)
