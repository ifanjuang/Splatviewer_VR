#pragma once
#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SplatLibraryWidget.generated.h"
class USplatLibraryModel;
class UTextBlock;
class UEditableTextBox;
class UButton;
class UVerticalBox;

UCLASS()
class SPLATVIEWER_API USplatLibraryWidget : public UUserWidget {
 GENERATED_BODY()
public:
 void InitializeLibrary(const FString& InitialDirectory,bool bInVR);
 void RefreshView();
 void ReportFolderLoadResult(const FString& Message);
 UFUNCTION() void CancelPreparation();
 UFUNCTION() void TogglePlayback();
 UFUNCTION() void IncreaseFPS();
 UFUNCTION() void DecreaseFPS();
 UFUNCTION() void Previous();
 UFUNCTION() void Next();
 UFUNCTION() void OpenSelected();
 UFUNCTION() void EnterSelectedFolder();
 UFUNCTION() void Parent();
 UFUNCTION() void Favorites();
 UFUNCTION() void ToggleFavorite();
 UFUNCTION() void OpenCurrent();
 UFUNCTION() void PreviousFrame();
 UFUNCTION() void NextFrame();
 UFUNCTION() void ClosePanel();
protected:
 virtual TSharedRef<SWidget> RebuildWidget() override;
private:
 UButton* AddButton(UVerticalBox* Box,const TCHAR* Label);
 void SetStatus(const FString& Message);
 void OpenPath(const FString& Path,bool bAllowNavigation);
 void StepFrame(int32 Delta);
 UPROPERTY() TObjectPtr<USplatLibraryModel> Model;
 UPROPERTY() TObjectPtr<UTextBlock> Location;
 UPROPERTY() TObjectPtr<UTextBlock> Listing;
 UPROPERTY() TObjectPtr<UTextBlock> Details;
 UPROPERTY() TObjectPtr<UTextBlock> Status;
 UPROPERTY() TObjectPtr<UEditableTextBox> Address;
 UFUNCTION() void NavigateAddress();
 bool bVR=false;
};
