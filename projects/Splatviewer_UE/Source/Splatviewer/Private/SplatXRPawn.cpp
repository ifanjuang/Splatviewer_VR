#include "SplatXRPawn.h"
#include "SplatLabGameMode.h"
#include "Camera/CameraComponent.h"
#include "Components/InputComponent.h"
#include "Components/SceneComponent.h"
#include "MotionControllerComponent.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "Engine/World.h"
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
}

void ASplatXRPawn::SetupPlayerInputComponent(UInputComponent* Input) {
 Super::SetupPlayerInputComponent(Input);
 Input->BindAxis(TEXT("XRLeftGrip"),this,&ASplatXRPawn::SetLeftGrip);
 Input->BindAxis(TEXT("XRRightGrip"),this,&ASplatXRPawn::SetRightGrip);
 Input->BindAxis(TEXT("XRForward"),this,&ASplatXRPawn::Forward);
 Input->BindAxis(TEXT("XRRight"),this,&ASplatXRPawn::Right);
 Input->BindAxis(TEXT("XRTurn"),this,&ASplatXRPawn::Turn);
 Input->BindAxis(TEXT("XRVertical"),this,&ASplatXRPawn::Vertical);
}
void ASplatXRPawn::Tick(float Dt) {
 Super::Tick(Dt);
 if (!IsLocallyControlled()) return;
 if (UpdateInteraction(Dt) || bLocomotionBlocked) { bSnapReady=false; return; }
 Dt=FMath::Clamp(Dt,0.0f,0.05f);
 const FRotator Yaw(0,Camera->GetComponentRotation().Yaw,0);
 const auto Dead=[this](float V){return FMath::Abs(V)>StickDeadzone ? V : 0.0f;};
 const FVector2D Stick(Dead(ForwardAxis),Dead(RightAxis));
 const FVector Delta=Yaw.RotateVector(FVector(Stick.X,Stick.Y,0))*MoveSpeedCm*Dt+FVector(0,0,Dead(VerticalAxis)*VerticalSpeedCm*Dt);
 AddActorWorldOffset(Delta);
 // Rotate around the tracked head, not the room origin.
 const FVector Pivot=Camera->GetComponentLocation();
 float Angle=0;
 if (bSnapTurn) {
  if (FMath::Abs(TurnAxis)>0.7f && bSnapReady) { Angle=FMath::Sign(TurnAxis)*SnapAngle; bSnapReady=false; }
  else if (FMath::Abs(TurnAxis)<0.3f) bSnapReady=true;
 } else Angle=Dead(TurnAxis)*TurnSpeedDegrees*Dt;
 AddActorWorldRotation(FRotator(0,Angle,0));
 AddActorWorldOffset(Pivot-Camera->GetComponentLocation());
}

bool ASplatXRPawn::UpdateInteraction(float Dt) {
 auto* Mode=GetWorld()?GetWorld()->GetAuthGameMode<ASplatLabGameMode>():nullptr;
 FTransform Applied,Out; uint64 Id=0;
 if (!Mode || !Mode->TryGetPlacement(Applied,Id)) { Interaction.Reset(); ActiveRequestId=0; return false; }
 if (Id!=ActiveRequestId) { Interaction.Reset(); ActiveRequestId=Id; }
 Interaction.PrecisionGain=GrabPrecisionGain;
 Interaction.bAdaptiveRotation=bAdaptiveGrabRotation;
 if (Interaction.Update(Dt,bLocomotionBlocked,LeftController->IsTracked(),RightController->IsTracked(),
  LeftGrip,RightGrip,LeftController->GetComponentTransform(),RightController->GetComponentTransform(),Applied,Out)) {
  if (!Mode->ApplyPlacement(Out)) Interaction.Reset();
 }
 return Interaction.IsBlockingNavigation();
}
