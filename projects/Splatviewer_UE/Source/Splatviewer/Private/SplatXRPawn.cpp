#include "SplatXRPawn.h"
#include "SplatLibraryController.h"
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
 Input->BindAxis(TEXT("XRRightGrip"),this,&ASplatXRPawn::SetRightGrip);
 Input->BindAxis(TEXT("XRRightTrigger"),this,&ASplatXRPawn::SetRightTrigger);
 Input->BindAxis(TEXT("XRForward"),this,&ASplatXRPawn::Forward);
 Input->BindAxis(TEXT("XRRight"),this,&ASplatXRPawn::Right);
 Input->BindAxis(TEXT("XRTurn"),this,&ASplatXRPawn::Turn);
 Input->BindAxis(TEXT("XRVertical"),this,&ASplatXRPawn::Vertical);
}
void ASplatXRPawn::Tick(float Dt) {
 Super::Tick(Dt);
 if (!IsLocallyControlled()) return;
 // Only the two shared thumbstick axes are temporarily routed to the menu
 // with its explicit left-trigger modifier. Grip/trigger navigation is independent.
 const auto* LibraryController=Cast<ASplatLibraryController>(GetController());
 const bool bMenuAxes=LibraryController && LibraryController->IsMenuAxisCapture();
 if (bMenuAxes) { bVerticalNeedsNeutral=true; bTurnNeedsNeutral=true; }
 else {
  if (FMath::Abs(VerticalAxis)<StickDeadzone) bVerticalNeedsNeutral=false;
  if (FMath::Abs(TurnAxis)<StickDeadzone) bTurnNeedsNeutral=false;
 }
 if (UpdateCameraNavigation(Dt)) { bSnapReady=false; UpdateTrackedHands(); return; }
 Dt=FMath::Clamp(Dt,0.0f,0.05f);
 const FRotator Yaw(0,Camera->GetComponentRotation().Yaw,0);
 const auto Dead=[this](float V){return FMath::Abs(V)>StickDeadzone ? V : 0.0f;};
 const FVector2D Stick(Dead(ForwardAxis),Dead(RightAxis));
 const FVector Delta=Yaw.RotateVector(FVector(Stick.X,Stick.Y,0))*MoveSpeedCm*Dt+FVector(0,0,Dead(bVerticalNeedsNeutral?0.f:VerticalAxis)*VerticalSpeedCm*Dt);
 AddActorWorldOffset(Delta);
 // Rotate around the tracked head, not the room origin.
 const FVector Pivot=Camera->GetComponentLocation();
 const float EffectiveTurn=bTurnNeedsNeutral?0.f:TurnAxis;
 float Angle=0;
 if (bSnapTurn) {
  if (FMath::Abs(EffectiveTurn)>0.7f && bSnapReady) { Angle=FMath::Sign(EffectiveTurn)*SnapAngle; bSnapReady=false; }
  else if (FMath::Abs(EffectiveTurn)<0.3f) bSnapReady=true;
 } else Angle=Dead(EffectiveTurn)*TurnSpeedDegrees*Dt;
 AddActorWorldRotation(FRotator(0,Angle,0));
 AddActorWorldOffset(Pivot-Camera->GetComponentLocation());
 UpdateTrackedHands();
}

bool ASplatXRPawn::UpdateCameraNavigation(float Dt) {
 Navigation.bSmoothRotation=bSmoothGrabRotation;
 const FTransform LocalHand=RightController->GetRelativeTransform()*TrackingOrigin->GetRelativeTransform();
 const FTransform Applied=GetActorTransform();
 FTransform Out;
 if (Navigation.Update(Dt,RightController->IsTracked(),RightGrip,RightTrigger,LocalHand,Applied,Out)
     && !Out.Equals(Applied,1.e-6)) {
  if (SetActorTransform(Out,false,nullptr,ETeleportType::TeleportPhysics)) MarkHandCaptureDiscontinuity();
  else { Navigation.Mode=FXRCameraNavigation::EMode::Suspended; Navigation.Filter.Reset(); }
 }
 return Navigation.IsActive();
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
 if (HandCapture.IsRecording())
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
