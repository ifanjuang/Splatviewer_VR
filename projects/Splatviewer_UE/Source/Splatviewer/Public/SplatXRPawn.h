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
private:
 UPROPERTY(VisibleAnywhere) TObjectPtr<USceneComponent> TrackingOrigin;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Camera;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UMotionControllerComponent> LeftController;
 UPROPERTY(VisibleAnywhere) TObjectPtr<UMotionControllerComponent> RightController;
};
