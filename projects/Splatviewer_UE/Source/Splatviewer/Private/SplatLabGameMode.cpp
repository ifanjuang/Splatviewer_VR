#include "SplatLabGameMode.h"
#include "GuwinstonRenderer.h"
#include "HumanAssetAppearanceActor.h"
#include "SplatXRPawn.h"
#include "GameFramework/DefaultPawn.h"
#include "Engine/World.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

ASplatLabGameMode::ASplatLabGameMode() {
 DefaultPawnClass=FParse::Param(FCommandLine::Get(),TEXT("vr")) && !FParse::Param(FCommandLine::Get(),TEXT("desktop")) ? ASplatXRPawn::StaticClass() : ADefaultPawn::StaticClass();
}
ASplatLabGameMode::~ASplatLabGameMode() = default;
void ASplatLabGameMode::StartPlay() {
 Super::StartPlay();

 FString AppearancePath;
 FString SplatPath;
 FString BindingPhysicsPath;
 FParse::Value(FCommandLine::Get(),TEXT("BindingPhysics="),BindingPhysicsPath);
 const bool bHasAppearance=FParse::Value(
  FCommandLine::Get(),TEXT("Appearance="),AppearancePath
 );
 const bool bHasSplat=FParse::Value(
  FCommandLine::Get(),TEXT("Splat="),SplatPath
 );

 if (bHasAppearance) {
  if (!BindingPhysicsPath.IsEmpty()) UE_LOG(LogTemp,Warning,TEXT("-BindingPhysics currently supports direct -Splat diagnostics only"));
  if (bHasSplat) {
   UE_LOG(
    LogTemp,
    Warning,
    TEXT("-Appearance takes precedence over -Splat; direct splat argument ignored")
   );
  }

  FActorSpawnParameters SpawnParameters;
  SpawnParameters.Name=TEXT("HumanAssetAppearance");
  SpawnParameters.SpawnCollisionHandlingOverride=
   ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

  AppearanceActor=GetWorld()->SpawnActor<AHumanAssetAppearanceActor>(
   AHumanAssetAppearanceActor::StaticClass(),
   FTransform::Identity,
   SpawnParameters
  );

  if (!AppearanceActor) {
   UE_LOG(LogTemp,Error,TEXT("Could not spawn Human Asset Appearance actor"));
   return;
  }

  const FString AbsolutePath=FPaths::ConvertRelativePathToFull(AppearancePath);
  if (!AppearanceActor->LoadAppearanceAsset(AbsolutePath)) {
   UE_LOG(
    LogTemp,
    Error,
    TEXT("Appearance load failed: %s"),
    *AppearanceActor->GetLastError()
   );
   AppearanceActor->Destroy();
   AppearanceActor=nullptr;
   return;
  }

  Placement=AppearanceActor->GetActorTransform();
  bPlacementAvailable=true;

  UE_LOG(
   LogTemp,
   Display,
   TEXT("Human Asset Appearance accepted: engine=%s path=%s"),
   *AppearanceActor->GetGeometryEngine(),
   *AbsolutePath
  );
  return;
 }

 if (bHasSplat) {
  Renderer=MakeUnique<FGuwinstonRenderer>(GetWorld());

  FSplatLoadRequest Request;
  Request.AbsolutePath=FPaths::ConvertRelativePathToFull(SplatPath);
  if (!BindingPhysicsPath.IsEmpty()) Request.BindingPhysicsPath=FPaths::ConvertRelativePathToFull(BindingPhysicsPath);
  if (!Renderer->BeginLoad(Request)) {
   UE_LOG(LogTemp,Error,TEXT("Splat lab load failed: %s"),*Renderer->GetStatus().Error);
  } else {
   Placement=Request.Placement; bPlacementAvailable=true;
   UE_LOG(LogTemp,Display,TEXT("Splat lab import accepted; GPU readiness not verified"));
  }
 }
}
void ASplatLabGameMode::EndPlay(const EEndPlayReason::Type Reason) {
 bPlacementAvailable=false;

 if (AppearanceActor) {
  AppearanceActor->UnloadAppearance();
  AppearanceActor->Destroy();
  AppearanceActor=nullptr;
 }

 if (Renderer) {
  Renderer->Shutdown();
  Renderer.Reset();
 }

 Super::EndPlay(Reason);
}

bool ASplatLabGameMode::TryGetPlacement(FTransform& Out,uint64& RequestId) const {
 if (!bPlacementAvailable) return false;

 if (AppearanceActor) {
  Out=AppearanceActor->GetActorTransform();
  RequestId=static_cast<uint64>(AppearanceActor->GetLoadGeneration());
  return true;
 }

 if (!Renderer) return false;
 Out=Placement;
 RequestId=Renderer->GetStatus().RequestId;
 return true;
}

bool ASplatLabGameMode::ApplyPlacement(const FTransform& Value) {
 if (!bPlacementAvailable || Value.ContainsNaN()) return false;

 if (AppearanceActor) {
  if (!AppearanceActor->SetActorTransform(
   Value,
   false,
   nullptr,
   ETeleportType::TeleportPhysics
  )) {
   return false;
  }
  Placement=Value;
  return true;
 }

 if (!Renderer || !Renderer->SetPlacement(Value)) return false;
 Placement=Value;
 return true;
}
