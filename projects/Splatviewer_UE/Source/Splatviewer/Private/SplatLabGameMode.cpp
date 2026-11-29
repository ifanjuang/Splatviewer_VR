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
   UE_LOG(LogTemp,Display,TEXT("Splat lab import accepted; GPU readiness not verified"));
  }
 }
}
void ASplatLabGameMode::EndPlay(const EEndPlayReason::Type Reason) {
 if (Renderer) { Renderer->Shutdown(); Renderer.Reset(); }
 Super::EndPlay(Reason);
}
