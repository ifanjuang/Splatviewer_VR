#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SplatLabGameMode.generated.h"

class FGuwinstonRenderer;
UCLASS()
class SPLATVIEWER_API ASplatLabGameMode : public AGameModeBase {
 GENERATED_BODY()
public:
 ASplatLabGameMode();
 virtual ~ASplatLabGameMode() override;
 virtual void StartPlay() override;
 virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
private:
 TUniquePtr<FGuwinstonRenderer> Renderer;
};
