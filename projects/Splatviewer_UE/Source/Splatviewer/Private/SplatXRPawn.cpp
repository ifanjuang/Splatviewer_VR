#include "SplatXRPawn.h"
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
 UHeadMountedDisplayFunctionLibrary::SetTrackingOrigin(EHMDTrackingOrigin::Floor);
 UHeadMountedDisplayFunctionLibrary::SetWorldToMetersScale(this,100.0f);
}

void ASplatXRPawn::SetupPlayerInputComponent(UInputComponent* Input) {
 Super::SetupPlayerInputComponent(Input);
 Input->BindAxis(TEXT("XRForward"),this,&ASplatXRPawn::Forward);
 Input->BindAxis(TEXT("XRRight"),this,&ASplatXRPawn::Right);
 Input->BindAxis(TEXT("XRTurn"),this,&ASplatXRPawn::Turn);
 Input->BindAxis(TEXT("XRVertical"),this,&ASplatXRPawn::Vertical);
}
void ASplatXRPawn::Tick(float Dt) {
 Super::Tick(Dt);
 if (!IsLocallyControlled()) return;
 Dt=FMath::Clamp(Dt,0.0f,0.05f);
 const FRotator Yaw(0,Camera->GetComponentRotation().Yaw,0);
 const FVector2D Stick=FVector2D(ForwardAxis,RightAxis).GetClampedToMaxSize(1.0);
 const FVector Delta=Yaw.RotateVector(FVector(Stick.X,Stick.Y,0))*MoveSpeedCm*Dt+FVector(0,0,VerticalAxis*VerticalSpeedCm*Dt);
 AddActorWorldOffset(Delta);
 // Rotate around the tracked head, not the room origin.
 const FVector Pivot=Camera->GetComponentLocation();
 AddActorWorldRotation(FRotator(0,TurnAxis*TurnSpeedDegrees*Dt,0));
 AddActorWorldOffset(Pivot-Camera->GetComponentLocation());
}
