#include "SplatXRPawn.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "MotionControllerComponent.h"
#include "HeadMountedDisplayFunctionLibrary.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"

ASplatXRPawn::ASplatXRPawn() {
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
