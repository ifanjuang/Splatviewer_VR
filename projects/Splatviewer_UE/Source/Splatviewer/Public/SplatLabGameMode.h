#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SplatLabGameMode.generated.h"

class FGuwinstonRenderer;
class AHumanAssetAppearanceActor;
UCLASS()
class SPLATVIEWER_API ASplatLabGameMode : public AGameModeBase {
 GENERATED_BODY()
public:
 ASplatLabGameMode();
 virtual ~ASplatLabGameMode() override;
 virtual void StartPlay() override;
 virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
 bool TryGetPlacement(FTransform& Out,uint64& RequestId) const;
 bool ApplyPlacement(const FTransform& Value);
private:
 FTransform Placement=FTransform::Identity;
 bool bPlacementAvailable=false;
 TUniquePtr<FGuwinstonRenderer> Renderer;

 UPROPERTY(Transient)
 TObjectPtr<AHumanAssetAppearanceActor> AppearanceActor=nullptr;
};
