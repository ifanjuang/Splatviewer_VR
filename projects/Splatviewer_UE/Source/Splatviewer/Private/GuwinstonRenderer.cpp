#include "GuwinstonRenderer.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMisc.h"
#include "SapiensPhysicsRuntimeAsset.h"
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
 if (!FMath::IsFinite(Request.UniformSourceScale) || Request.UniformSourceScale <= 0.0 || Request.Placement.ContainsNaN())
  return Fail(TEXT("Invalid placement or scale"));
 Status.State=ESplatLoadState::Loading;
 Status.Phase=ESplatLoadPhase::Reading;
 auto* A=World->SpawnActor<AGaussianSplatActor>();
 if (!A) return Fail(TEXT("Actor creation failed"));
 Actor=A;
 auto* Asset=NewObject<UGaussianSplatAsset>(A, NAME_None, RF_Transient);
#if defined(SPLATVIEWER_GUWINSTON_BINDING_MAPPING)
 FString VerifiedSha;
 int64 VerifiedSize=-1;
 FDateTime VerifiedTime;
 if (!Request.BindingPhysicsPath.IsEmpty()) {
  // Diagnostic import only. Release the temporary PLY bytes before the
  // upstream loader allocates its streams. Larger assets remain static.
  const int64 Size=IFileManager::Get().FileSize(*Request.AbsolutePath);
  const FDateTime Time=IFileManager::Get().GetTimeStamp(*Request.AbsolutePath);
  TArray<uint8> Bytes;
  FSHA256Signature Signature{};
  if (Size>0 && Size<MAX_int32 && FFileHelper::LoadFileToArray(Bytes,*Request.AbsolutePath)
      && Bytes.Num()==Size && FPlatformMisc::GetSHA256Signature(Bytes.GetData(),static_cast<uint32>(Bytes.Num()),Signature)) {
   VerifiedSha=Signature.ToString();
   VerifiedSize=Size; VerifiedTime=Time;
   Asset->EnableLabSourceMapping(true);
  } else {
   UE_LOG(LogTemp,Warning,TEXT("Binding diagnostics unavailable: source SHA256 could not be verified; retaining static rendering"));
  }
 }
#else
 if (!Request.BindingPhysicsPath.IsEmpty())
  UE_LOG(LogTemp,Warning,TEXT("Binding diagnostics require the pinned Guwinston source mapping patch; retaining static rendering"));
#endif
 if (!Asset->LoadFromPly(Request.AbsolutePath) || !Asset->IsLoaded()) {
  Unload(); return Fail(TEXT("PLY import failed"));
 }
 UnitScale=Request.UniformSourceScale;
 SetPlacement(Request.Placement);
 A->SetGaussianSplatAsset(Asset);
 Status.SplatCount=Asset->SplatCount;
#if defined(SPLATVIEWER_GUWINSTON_BINDING_MAPPING)
 if (!VerifiedSha.IsEmpty()) {
  const TArray<int32> PackedToSource=Asset->TakeLabPackedToSource();
  FSapiensPhysicsRuntimeAsset Physics;
  FGaussianSurfaceBindings Bindings;
  FString Error;
  if (IFileManager::Get().FileSize(*Request.AbsolutePath)!=VerifiedSize ||
      IFileManager::Get().GetTimeStamp(*Request.AbsolutePath)!=VerifiedTime) {
   Error=TEXT("Source changed during import");
  } else if (Physics.LoadFromFile(Request.BindingPhysicsPath,Error)
      && Bindings.Load(Physics,VerifiedSha,Asset->SplatCount,Error)
      && Bindings.BuildRendererOrder(PackedToSource,DiagnosticPackedOwners,Error)) {
   DiagnosticSimilarity=Bindings.GetSimilarity();
   UE_LOG(LogTemp,Display,TEXT("Binding diagnostics: %d/%d bound; CPU packed-order buffer %lld bytes; GPU deformation not enabled"),
       Bindings.GetBoundCount(),Bindings.Num(),static_cast<long long>(DiagnosticPackedOwners.Num())*sizeof(int32));
  }
  if (!Error.IsEmpty()) {
   DiagnosticPackedOwners.Reset();
   UE_LOG(LogTemp,Warning,TEXT("Binding diagnostics rejected: %s; retaining static rendering"),*Error);
  }
  Asset->EnableLabSourceMapping(false);
 }
#endif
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
 DiagnosticPackedOwners.Reset();
 DiagnosticSimilarity=FGaussianBindingSimilarity{};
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
