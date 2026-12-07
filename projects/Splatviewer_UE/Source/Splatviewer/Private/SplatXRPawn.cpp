#include "SplatXRPawn.h"
#include "SplatLabGameMode.h"
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "MotionControllerComponent.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

ASplatXRPawn::ASplatXRPawn() {
 PrimaryActorTick.bCanEverTick=true;
 RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
 TrackingOrigin=CreateDefaultSubobject<USceneComponent>(TEXT("TrackingOrigin"));
 TrackingOrigin->SetupAttachment(RootComponent);
 Camera=CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
 Camera->SetupAttachment(TrackingOrigin);
 Camera->bLockToHmd=true;
 Camera->bUsePawnControlRotation=false;
 LeftController=CreateDefaultSubobject<UMotionControllerComponent>(TEXT("LeftController"));
 LeftController->SetupAttachment(TrackingOrigin);
 LeftController->SetTrackingMotionSource(FName(TEXT("Left")));
 RightController=CreateDefaultSubobject<UMotionControllerComponent>(TEXT("RightController"));
 RightController->SetupAttachment(TrackingOrigin);
 RightController->SetTrackingMotionSource(FName(TEXT("Right")));
}
void ASplatXRPawn::BeginPlay() {
 Super::BeginPlay();
 AddTickPrerequisiteComponent(LeftController);
 AddTickPrerequisiteComponent(RightController);
 UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::Floor);
 UHeadMountedDisplayFunctionLibrary::SetWorldToMetersScale(this,100.0f);
 if (IsLocallyControlled() && FParse::Param(FCommandLine::Get(),TEXT("CaptureHands"))) StartHandCapture();
}

void ASplatXRPawn::SetupPlayerInputComponent(UInputComponent* Input) {
 Super::SetupPlayerInputComponent(Input);
 Input->BindAxis(TEXT("XRLeftGrip"),this,&ASplatXRPawn::SetLeftGrip);
 Input->BindAxis(TEXT("XRRightGrip"),this,&ASplatXRPawn::SetRightGrip);
 Input->BindAxis(TEXT("XRLeftTrigger"),this,&ASplatXRPawn::SetLeftTrigger);
 Input->BindAxis(TEXT("XRRightTrigger"),this,&ASplatXRPawn::SetRightTrigger);
 Input->BindAxis(TEXT("XRForward"),this,&ASplatXRPawn::Forward);
 Input->BindAxis(TEXT("XRRight"),this,&ASplatXRPawn::Right);
 Input->BindAxis(TEXT("XRTurn"),this,&ASplatXRPawn::Turn);
 Input->BindAxis(TEXT("XRVertical"),this,&ASplatXRPawn::Vertical);
}
namespace {
 float AnatomyValue(float V) { return FMath::IsFinite(V)?FMath::Clamp(V,0.f,1.f):0.f; }
}

bool ASplatXRPawn::AnatomyInputsNeutral() const {
 return FMath::Abs(LeftGrip)<.35f && FMath::Abs(RightGrip)<.35f &&
        FMath::Abs(LeftTrigger)<.15f && FMath::Abs(RightTrigger)<.15f;
}
void ASplatXRPawn::SuspendAnatomy() {
 if (bAnatomyReady) MarkHandCaptureDiscontinuity();
 bAnatomyReady=false;
}
void ASplatXRPawn::SetLocomotionBlocked(bool bBlocked) {
 bLocomotionBlocked=bBlocked;
 bWaitForNeutral=true;
 bSnapReady=false;
 CameraClutch.Suspend();
 SuspendAnatomy();
}
float ASplatXRPawn::GetAnatomyGrip(bool bRight) const {
 const auto* Hand=bRight?RightController.Get():LeftController.Get();
 return CanInteractWithAnatomy() && Hand && Hand->IsTracked()?AnatomyValue(bRight?RightGrip:LeftGrip):0.f;
}
float ASplatXRPawn::GetAnatomyTrigger(bool bRight) const {
 const auto* Hand=bRight?RightController.Get():LeftController.Get();
 return CanInteractWithAnatomy() && Hand && Hand->IsTracked()?AnatomyValue(bRight?RightTrigger:LeftTrigger):0.f;
}

void ASplatXRPawn::Tick(float Dt) {
 Super::Tick(Dt);
 if (!IsLocallyControlled()) return;
 // Keep capture epochs separated across asset changes, independently of navigation.
 auto* Mode=GetWorld()?GetWorld()->GetAuthGameMode<ASplatLabGameMode>():nullptr;
 FTransform AssetPlacement;
 uint64 RequestId=0;
 if (!Mode || !Mode->TryGetPlacement(AssetPlacement,RequestId)) RequestId=0;
 if (RequestId!=ActiveRequestId) { ActiveRequestId=RequestId; MarkHandCaptureDiscontinuity(); }

 const auto* PC=Cast<APlayerController>(GetController());
 static const FKey AKey(FName(TEXT("OculusTouch_Right_A_Click")));
 static const FKey BKey(FName(TEXT("OculusTouch_Right_B_Click")));
 // Read physical held state; the same keys remain contextual menu actions.
 const bool A=PC && PC->IsInputKeyDown(AKey);
 const bool B=PC && PC->IsInputKeyDown(BKey);
 const auto Dead=[this](float V){return FMath::IsFinite(V)&&FMath::Abs(V)>StickDeadzone ? V : 0.0f;};
 const bool bSticksNeutral=Dead(ForwardAxis)==0 && Dead(RightAxis)==0 &&
     Dead(TurnAxis)==0 && Dead(VerticalAxis)==0;
 FTransform Out;
 if (bLocomotionBlocked || bWaitForNeutral || !PC) {
  CameraClutch.Suspend(); SuspendAnatomy();
  if (PC && !bLocomotionBlocked && !A && !B && AnatomyInputsNeutral() && bSticksNeutral) {
   bWaitForNeutral=false;
   CameraClutch.Update(Dt,false,false,false,false,FTransform::Identity,GetActorTransform(),Out);
   bAnatomyReady=true;
  }
  UpdateTrackedHands(); return;
 }

 const FTransform Rig=GetActorTransform();
 if (A || B) {
  SuspendAnatomy(); bSnapReady=false;
  // Controller pose in the rig's own frame, independent of the last virtual
  // camera movement. Only the pawn moves; never ApplyPlacement to the asset.
  const FTransform Hand=RightController->GetComponentTransform().GetRelativeTransform(Rig);
  if (CameraClutch.Update(Dt,A,B,false,RightController->IsTracked(),Hand,Rig,Out)) {
   if (!SetActorTransform(Out,false,nullptr,ETeleportType::TeleportPhysics)) CameraClutch.Suspend();
  }
  UpdateTrackedHands(); return;
 }
 CameraClutch.Update(Dt,false,false,false,false,FTransform::Identity,Rig,Out);

 // Optional legacy locomotion only; disabled by default. Never allow camera
 // motion to become a physical hand force through the anatomical gate.
 if (bEnableStickLocomotion && !bSticksNeutral) {
  SuspendAnatomy();
  Dt=FMath::IsFinite(Dt)?FMath::Clamp(Dt,0.0f,0.05f):0.f;
  const FRotator Yaw(0,Camera->GetComponentRotation().Yaw,0);
  const FVector2D Stick(Dead(ForwardAxis),Dead(RightAxis));
  AddActorWorldOffset(Yaw.RotateVector(FVector(Stick.X,Stick.Y,0))*MoveSpeedCm*Dt+
      FVector(0,0,Dead(VerticalAxis)*VerticalSpeedCm*Dt));
  const FVector Pivot=Camera->GetComponentLocation();
  float Angle=0;
  if (bSnapTurn) {
   if (FMath::Abs(TurnAxis)>0.7f && bSnapReady) { Angle=FMath::Sign(TurnAxis)*SnapAngle; bSnapReady=false; }
   else if (FMath::Abs(TurnAxis)<0.3f) bSnapReady=true;
  } else Angle=Dead(TurnAxis)*TurnSpeedDegrees*Dt;
  AddActorWorldRotation(FRotator(0,Angle,0));
  AddActorWorldOffset(Pivot-Camera->GetComponentLocation());
 } else {
  bSnapReady=true;
  // Do not reactivate a grip/trigger that remained held during navigation.
  if (!bAnatomyReady && AnatomyInputsNeutral()) bAnatomyReady=true;
 }
 UpdateTrackedHands();
}

void ASplatXRPawn::UpdateTrackedHands()
{
 UWorld* World=GetWorld();
 if (!World) { LeftHand=FSplatTrackedHand{}; RightHand=FSplatTrackedHand{}; return; }
 const float Scale=World->GetWorldSettings()->WorldToMeters;
 FXRHandTrackingState States[2];
 for (int32 I=0; I<2; ++I)
 {
  const bool bRight=I==1;
  FSplatTrackedHand& Hand=bRight?RightHand:LeftHand;
  FXRHandTrackingState& State=States[I];
  UHeadMountedDisplayFunctionLibrary::GetHandTrackingState(
   this,EXRSpaceType::UnrealWorldSpace,bRight?EControllerHand::Right:EControllerHand::Left,State);
  Hand.Update(State,bRight,Scale);
  if (!bShowHandProxies) continue;
  const FColor Color=bRight?FColor::Cyan:FColor::Green;
  for (const FSplatHandCapsule& C:Hand.Capsules)
  {
   const FVector D=C.B-C.A;
   if (D.IsNearlyZero()) DrawDebugSphere(World,C.A,C.Radius,12,Color,false,0.f,0,.1f);
   else DrawDebugCapsule(World,(C.A+C.B)*.5f,D.Size()*.5f+C.Radius,C.Radius,
                        FQuat::FindBetweenNormals(FVector::UpVector,D.GetSafeNormal()),Color,false,0.f,0,.1f);
  }
 }
 // Captures are anatomy-session samples, not virtual navigation sweeps.
 if (HandCapture.IsRecording() && CanInteractWithAnatomy())
 {
  const FTransform Origin=TrackingOrigin->GetComponentTransform();
  if (bCaptureOriginValid &&
     (FVector::Distance(Origin.GetLocation(),CaptureOrigin.GetLocation())>.08*Scale ||
      Origin.GetRotation().AngularDistance(CaptureOrigin.GetRotation())>FMath::DegreesToRadians(20.0)))
    HandCapture.Discontinuity();
  CaptureOrigin=Origin; bCaptureOriginValid=true;
  if (!HandCapture.Record(States[0],States[1],FPlatformTime::Seconds()-CaptureStartSeconds,Scale))
    StopHandCapture();
 }
}

bool ASplatXRPawn::StartHandCapture()
{
 if (!IsLocallyControlled()) return false;
 if (HandCapture.IsRecording()) return true;
 const FString Dir=FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("HandCaptures"));
 IFileManager::Get().MakeDirectory(*Dir,true);
 const FString Path=FPaths::Combine(Dir,TEXT("xr-hands-")+FGuid::NewGuid().ToString(EGuidFormats::Digits)+TEXT(".jsonl"));
 if (!HandCapture.Start(Path)) return false;
 CaptureStartSeconds=FPlatformTime::Seconds(); bCaptureOriginValid=false;
 UE_LOG(LogTemp,Display,TEXT("Local XR hand capture: %s"),*Path);
 return true;
}

void ASplatXRPawn::StopHandCapture() { HandCapture.Stop(); bCaptureOriginValid=false; }
void ASplatXRPawn::MarkHandCaptureDiscontinuity()
{
 if (HandCapture.IsRecording()) HandCapture.Discontinuity();
 bCaptureOriginValid=false;
}
void ASplatXRPawn::EndPlay(const EEndPlayReason::Type Reason)
{
 StopHandCapture();
 Super::EndPlay(Reason);
}
