#include "SplatLabGameMode.h"
#include "GuwinstonRenderer.h"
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
 Renderer=MakeUnique<FGuwinstonRenderer>(GetWorld());
 FString Path;
 if (FParse::Value(FCommandLine::Get(),TEXT("Splat="),Path)) {
  FSplatLoadRequest Request;
  Request.AbsolutePath=FPaths::ConvertRelativePathToFull(Path);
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
 if (Renderer) { Renderer->Shutdown(); Renderer.Reset(); }
 Super::EndPlay(Reason);
}

bool ASplatLabGameMode::TryGetPlacement(FTransform& Out,uint64& RequestId) const {
 if (!Renderer || !bPlacementAvailable) return false;
 Out=Placement; RequestId=Renderer->GetStatus().RequestId; return true;
}
bool ASplatLabGameMode::ApplyPlacement(const FTransform& Value) {
 if (!Renderer || !bPlacementAvailable || Value.ContainsNaN() || !Renderer->SetPlacement(Value)) return false;
 Placement=Value; return true;
}
