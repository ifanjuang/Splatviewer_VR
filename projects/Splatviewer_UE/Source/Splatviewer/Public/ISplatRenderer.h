#pragma once
#include "CoreMinimal.h"

enum class ESplatLoadState : uint8 { Idle, Loading, Ready, Failed, Unloading };
struct FSplatLoadRequest {
 FString AbsolutePath;
 double MetersPerSourceUnit = 1.0;
 FTransform Placement = FTransform::Identity;
};
struct FSplatRendererStatus {
 ESplatLoadState State = ESplatLoadState::Idle;
 FString Error;
 int64 ResidentBytes = 0;
 int64 SplatCount = 0;
};
// Game-thread contract. Backends own async tasks and GPU fences.
// Unload invalidates pending requests; Shutdown drains owned work.
class ISplatRenderer {
public:
 virtual ~ISplatRenderer() = default;
 virtual FName GetBackendName() const = 0;
 virtual bool SupportsFile(const FString& AbsolutePath) const = 0;
 virtual bool BeginLoad(const FSplatLoadRequest& Request) = 0;
 virtual void Unload() = 0;
 virtual FSplatRendererStatus GetStatus() const = 0;
 virtual void Shutdown() = 0;
};
