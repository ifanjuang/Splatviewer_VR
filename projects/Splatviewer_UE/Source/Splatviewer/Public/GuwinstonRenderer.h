#pragma once
#include "ISplatRenderer.h"
#include "RenderCommandFence.h"
#include "GaussianSurfaceBindings.h"
class UWorld;
class AActor;
class UGaussianSplatAsset;
struct FGuwinstonAsyncState;
enum class EPreparedPoll : uint8 { Pending, Discarded, Failed, Submitted };
// Qualification adapter; synchronous upstream import, no cancellation.
class FGuwinstonRenderer final : public ISplatRenderer {
public:
 explicit FGuwinstonRenderer(UWorld* InWorld);
 ~FGuwinstonRenderer() override;
 FName GetBackendName() const override;
 FSplatRendererCapabilities GetCapabilities() const override;
 bool SupportsFile(const FString& AbsolutePath) const override;
 bool BeginLoad(const FSplatLoadRequest& Request) override;
 bool CancelLoad() override;
 bool CanPrepareAsync() const;
 bool CanBeginPrepare() const;
 int64 GetPreparedCacheBytes() const;
 void SetPreparedCacheBudget(int64 Bytes);
 bool BeginPrepare(const FSplatLoadRequest& Request,FString& Error);
 void WarmPendingGpu();
 EPreparedPoll PollPrepared(const FTransform& Placement,FString& Error);
 bool SetPlacement(const FTransform& Placement) override;
 bool GetActiveCenter(FVector& Center) const;
 void Unload() override;
 FSplatRendererStatus GetStatus() const override;
 void Shutdown() override;
private:
 void ReleaseActive();
 TWeakObjectPtr<UWorld> World;
 TWeakObjectPtr<AActor> Actor;
 TUniquePtr<FGuwinstonAsyncState> AsyncState;
 // Only the new transient render-only asset is eligible for early CPU release.
 TWeakObjectPtr<UObject> RenderOnlyAsset;
 FSplatRendererStatus Status;
 double UnitScale = 1.0;
 FBox LocalBounds=FBox(ForceInit);
 FRenderCommandFence ReleaseFence;
 FRenderCommandFence SubmissionFence;
 FRenderCommandFence WarmFence;
 TArray<int32> DiagnosticPackedOwners;
 FGaussianBindingSimilarity DiagnosticSimilarity;
};