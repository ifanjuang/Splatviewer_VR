#pragma once
#include "CoreMinimal.h"

// Game-thread contract. Implementations must marshal GPU work to the render thread.
// Completion is delivered on the game thread exactly once, including cancellation.
struct FSplatLoadRequest {
 FString AbsolutePath;
 double MetersPerSourceUnit = 1.0;
 FTransform SourceToWorld = FTransform::Identity;
};
struct FSplatLoadResult {
 bool bSuccess = false;
 FString Error;
 int64 GaussianCount = 0;
};
using FSplatLoadCompletion = TFunction<void(FSplatLoadResult)>;
class ISplatRendererBackend {
public:
 virtual ~ISplatRendererBackend() = default;
 virtual FString GetName() const = 0;
 virtual bool SupportsExtension(const FString& Extension) const = 0;
 virtual void LoadAsync(const FSplatLoadRequest& Request, FSplatLoadCompletion Completion) = 0;
 virtual void CancelPendingLoad() = 0;
 virtual void Unload() = 0;
 virtual bool IsReady() const = 0;
};
