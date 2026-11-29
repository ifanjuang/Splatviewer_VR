#pragma once
#include "CoreMinimal.h"

enum class ESplatLoadState : uint8 { Idle, Loading, Ready, Failed, Unloading, Cancelled };
enum class ESplatLoadPhase : uint8 { None, Reading, Decoding, Preparing, Uploading, Releasing };
struct FSplatRendererCapabilities {
 TArray<FString> Extensions;
 bool bAsyncLoad = false;
 bool bCancellation = false;
 bool bTemporalPlayback = false;
};
struct FSplatLoadRequest {
 FString AbsolutePath;
 // Source-unit conversion, applied exactly once by the backend.
 double MetersPerSourceUnit = 1.0;
 // Placement translation is in Unreal centimeters.
 FTransform Placement = FTransform::Identity;
};
struct FSplatRendererStatus {
 ESplatLoadState State = ESplatLoadState::Idle;
 ESplatLoadPhase Phase = ESplatLoadPhase::None;
 uint64 RequestId = 0;
 double Progress = -1.0; // Unknown, otherwise [0,1].
 FString Error;
 int64 CpuResidentBytes = -1;
 int64 GpuResidentBytes = -1;
 int64 SplatCount = -1;
};
// Game-thread contract. Ready requires completed GPU upload.
// Unload invalidates pending requests; Shutdown drains owned work.
// Unknown memory values must not be reported as zero.
class ISplatRenderer {
public:
 virtual ~ISplatRenderer() = default;
 virtual FName GetBackendName() const = 0;
 virtual FSplatRendererCapabilities GetCapabilities() const = 0;
 virtual bool SupportsFile(const FString& AbsolutePath) const = 0;
 virtual bool BeginLoad(const FSplatLoadRequest& Request) = 0;
 virtual bool CancelLoad() = 0;
 virtual bool SetPlacement(const FTransform& Placement) = 0;
 virtual void Unload() = 0;
 virtual FSplatRendererStatus GetStatus() const = 0;
 virtual void Shutdown() = 0;
};
