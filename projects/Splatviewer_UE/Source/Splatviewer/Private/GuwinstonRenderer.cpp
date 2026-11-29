#include "GuwinstonRenderer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/Paths.h"
#if SPLATVIEWER_WITH_GUWINSTON
#include "GaussianSplatActor.h"
#include "GaussianSplatAsset.h"
#endif

FGuwinstonRenderer::FGuwinstonRenderer(UWorld* InWorld): World(InWorld) {}
FGuwinstonRenderer::~FGuwinstonRenderer() { Shutdown(); }
FName FGuwinstonRenderer::GetBackendName() const { return TEXT("guwinston"); }
FSplatRendererCapabilities FGuwinstonRenderer::GetCapabilities() const {
 FSplatRendererCapabilities C;
#if SPLATVIEWER_WITH_GUWINSTON
 C.Extensions.Add(TEXT("ply"));
#endif
 return C;
}
bool FGuwinstonRenderer::SupportsFile(const FString& Path) const {
 return GetCapabilities().Extensions.Contains(FPaths::GetExtension(Path).ToLower());
}
bool FGuwinstonRenderer::BeginLoad(const FSplatLoadRequest& Request) {
 check(IsInGameThread());
 Unload();
 const uint64 Id = Status.RequestId + 1;
 Status = FSplatRendererStatus{};
 Status.RequestId = Id;
 auto Fail = [this](const TCHAR* Error) { Status.State=ESplatLoadState::Failed; Status.Error=Error; return false; };
#if SPLATVIEWER_WITH_GUWINSTON
 if (!World.IsValid() || !SupportsFile(Request.AbsolutePath) || FPaths::IsRelative(Request.AbsolutePath) || !FPaths::FileExists(Request.AbsolutePath))
  return Fail(TEXT("Invalid world or PLY path"));
 if (!FMath::IsFinite(Request.MetersPerSourceUnit) || Request.MetersPerSourceUnit <= 0.0 || Request.Placement.ContainsNaN())
  return Fail(TEXT("Invalid placement or scale"));
 Status.State=ESplatLoadState::Loading;
 Status.Phase=ESplatLoadPhase::Reading;
 auto* A=World->SpawnActor<AGaussianSplatActor>();
 if (!A) return Fail(TEXT("Actor creation failed"));
 Actor=A;
 auto* Asset=NewObject<UGaussianSplatAsset>(A, NAME_None, RF_Transient);
 if (!Asset->LoadFromPly(Request.AbsolutePath) || !Asset->IsLoaded()) {
  Unload(); return Fail(TEXT("PLY import failed"));
 }
 UnitScale=Request.MetersPerSourceUnit;
 SetPlacement(Request.Placement);
 A->SetGaussianSplatAsset(Asset);
 Status.SplatCount=Asset->SplatCount;
 // Upstream exposes no GPU completion notification. Do not claim GPU readiness.
 Status.State=ESplatLoadState::Submitted;
 Status.Phase=ESplatLoadPhase::Uploading;
 return true;
#else
 return Fail(TEXT("Guwinston plugin not installed in this lab"));
#endif
}
bool FGuwinstonRenderer::SetPlacement(const FTransform& Placement) {
 check(IsInGameThread());
 if (!Actor.IsValid() || Placement.ContainsNaN()) return false;
 FTransform T=Placement;
 T.SetScale3D(T.GetScale3D()*UnitScale);
 return Actor->SetActorTransform(T);
}
void FGuwinstonRenderer::Unload() {
 check(IsInGameThread());
 if (Actor.IsValid()) { Actor->Destroy(); Actor.Reset(); ReleaseFence.BeginFence(); }
 ++Status.RequestId; // invalidate all previous resource generations immediately
 Status.State=ESplatLoadState::Unloading;
 Status.Phase=ESplatLoadPhase::Releasing;
 Status.SplatCount=-1;
}
FSplatRendererStatus FGuwinstonRenderer::GetStatus() const {
 auto S=Status;
 if (S.State==ESplatLoadState::Unloading && ReleaseFence.IsFenceComplete()) { S.State=ESplatLoadState::Idle; S.Phase=ESplatLoadPhase::None; }
 return S;
}
void FGuwinstonRenderer::Shutdown() { Unload(); ReleaseFence.Wait(); }
