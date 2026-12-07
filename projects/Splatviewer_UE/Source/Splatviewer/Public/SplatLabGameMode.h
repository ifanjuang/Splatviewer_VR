#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "SplatFolderAsset.h"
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
 UFUNCTION(BlueprintCallable, Category="Splatviewer|Library")
 bool OpenAssetFolder(const FString& Directory,FString& Error);
 UFUNCTION(BlueprintCallable, Category="Splatviewer|Library")
 bool SelectAssetFrame(int32 FrameIndex,FString& Error);
 bool CycleSiblingAsset(int32 Direction,FString& Error);
 UFUNCTION(BlueprintPure, Category="Splatviewer|Library")
 FSplatFolderAsset GetCurrentFolderAsset() const { return CurrentFolderAsset; }
 const FSplatFolderAsset& GetCurrentFolderAssetRef() const { return CurrentFolderAsset; }
 UFUNCTION(BlueprintPure, Category="Splatviewer|Library")
 int32 GetCurrentFrameIndex() const { return CurrentFrameIndex; }
private:
 bool SubmitFolderFrame(const FSplatFolderAsset& Folder,int32 FrameIndex,const FTransform& NewPlacement,FString& Error);
 FSplatFolderAsset CurrentFolderAsset;
 int32 CurrentFrameIndex=INDEX_NONE;
 FTransform Placement=FTransform::Identity;
 bool bPlacementAvailable=false;
 TUniquePtr<FGuwinstonRenderer> Renderer;

 UPROPERTY(Transient)
 TObjectPtr<AHumanAssetAppearanceActor> AppearanceActor=nullptr;
};
