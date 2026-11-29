#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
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
 virtual void Tick(float DeltaSeconds) override;
 virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
 UPROPERTY(EditAnywhere, Category="Locomotion") float MoveSpeedCm=150.0f;
 UPROPERTY(EditAnywhere, Category="Locomotion") float TurnSpeedDegrees=60.0f;
 UPROPERTY(EditAnywhere, Category="Locomotion") float VerticalSpeedCm=100.0f;
private:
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
