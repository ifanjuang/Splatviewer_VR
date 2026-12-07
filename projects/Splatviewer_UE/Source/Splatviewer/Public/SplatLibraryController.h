#pragma once
#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "SplatLibraryController.generated.h"

class USplatLibraryWidget;
class UWidgetComponent;
class AActor;

UCLASS()
class SPLATVIEWER_API ASplatLibraryController : public APlayerController {
 GENERATED_BODY()
public:
 void ToggleLibrary();
 bool IsMenuAxisCapture() const;
protected:
 virtual void SetupInputComponent() override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
 void CloseLibrary();
 void OpenSelection();
 void ParentFolder();
 void ToggleFavorite();
 void ToggleFavoritesView();
 void OpenCurrent();
 void NavigateAxis(float V);
 void FrameAxis(float V);
 bool bLibraryOpen=false;
 bool bNavigateReady=false;
 bool bFrameReady=false;
 UPROPERTY() TObjectPtr<USplatLibraryWidget> Library;
 UPROPERTY() TObjectPtr<AActor> PanelActor;
 UPROPERTY() TObjectPtr<UWidgetComponent> Panel;
};
