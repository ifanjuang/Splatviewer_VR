#pragma once
#include "ISplatRenderer.h"
#include "RenderCommandFence.h"
#include "GaussianSurfaceBindings.h"
class UWorld;
class AActor;
// Qualification adapter; synchronous upstream import, no cancellation.
class FGuwinstonRenderer final : public ISplatRenderer {
public:
 explicit FGuwinstonRenderer(UWorld* InWorld);
 ~FGuwinstonRenderer() override;
 FName GetBackendName() const override;
 FSplatRendererCapabilities GetCapabilities() const override;
 bool SupportsFile(const FString& AbsolutePath) const override;
 bool BeginLoad(const FSplatLoadRequest& Request) override;
 bool CancelLoad() override { return false; }
 bool SetPlacement(const FTransform& Placement) override;
 void Unload() override;
 FSplatRendererStatus GetStatus() const override;
 void Shutdown() override;
private:
 TWeakObjectPtr<UWorld> World;
 TWeakObjectPtr<AActor> Actor;
 FSplatRendererStatus Status;
 double UnitScale = 1.0;
 FRenderCommandFence ReleaseFence;
 TArray<int32> DiagnosticPackedOwners;
 FGaussianBindingSimilarity DiagnosticSimilarity;
};