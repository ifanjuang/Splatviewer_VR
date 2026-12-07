#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "XRCameraNavigation.h"
#include "SplatTrackedHand.h"
#include "SplatHandCapture.h"
#include "SplatXRPawn.generated.h"
class USceneComponent;
class UCameraComponent;
class UMotionControllerComponent;
UCLASS()
class SPLATVIEWER_API ASplatXRPawn : public APawn {
 GENERATED_BODY()
public:
 ASplatXRPawn();
 virtual void BeginPlay() override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
 UFUNCTION(BlueprintCallable, Category="Hands") bool StartHandCapture();
 UFUNCTION(BlueprintCallable, Category="Hands") void StopHandCapture();
 UFUNCTION(BlueprintCallable, Category="Hands") void MarkHandCaptureDiscontinuity();
 virtual void Tick(float DeltaSeconds) override;
 virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
 UPROPERTY(EditAnywhere, Category="Locomotion") float MoveSpeedCm=250.0f;
 UPROPERTY(EditAnywhere, Category="Locomotion") float TurnSpeedDegrees=90.0f;
 UPROPERTY(EditAnywhere, Category="Locomotion") float SnapAngle=45.0f;
 UPROPERTY(EditAnywhere, Category="Locomotion") bool bSnapTurn=true;
 UPROPERTY(EditAnywhere, Category="Locomotion") float StickDeadzone=0.2f;
 UPROPERTY(EditAnywhere, Category="Locomotion") float VerticalSpeedCm=150.0f;
 UPROPERTY(EditAnywhere, Category="Locomotion") bool bSmoothGrabRotation=true;
 UPROPERTY(EditAnywhere, Category="Hands") bool bShowHandProxies=true;
 const FSplatTrackedHand& GetTrackedHand(bool bRight) const { return bRight?RightHand:LeftHand; }
private:
 FSplatTrackedHand LeftHand, RightHand;
 FSplatHandCapture HandCapture;
 bool bCaptureOriginValid=false;
 FTransform CaptureOrigin;
 double CaptureStartSeconds=0;
 void UpdateTrackedHands();
 FXRCameraNavigation Navigation;
 float RightGrip=0, RightTrigger=0;
 void SetRightGrip(float V) { RightGrip=V; }
 void SetRightTrigger(float V) { RightTrigger=V; }
 bool UpdateCameraNavigation(float Dt);
 bool bSnapReady=true;
 bool bVerticalNeedsNeutral=false,bTurnNeedsNeutral=false;
 float ForwardAxis=0, RightAxis=0, TurnAxis=0, VerticalAxis=0;
 void Forward(float V) { ForwardAxis=V; }
 void Right(float V) { RightAxis=V; }
 void Turn(float V) { TurnAxis=V; }
 void Vertical(float V) { VerticalAxis=V; }
 UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> TrackingOrigin;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UMotionControllerComponent> LeftController;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UMotionControllerComponent> RightController;
};
