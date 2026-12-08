#include "../SplatPreparedDiskCache.h"
#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSplatDiskCacheTest,"Splatviewer.Streaming.PersistentCache",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSplatDiskCacheTest::RunTest(const FString& Parameters) {
 const FString Root=FPaths::Combine(FPaths::ProjectSavedDir(),TEXT("SplatCacheTest-")+FGuid::NewGuid().ToString(EGuidFormats::Digits));
 const TArray<uint8> A={1,2,3},B={4,5,6};
 const FString KeyA=FSplatPreparedDiskCache::Digest(A),KeyB=FSplatPreparedDiskCache::Digest(B);
 TArray<uint8> Out;
 const int64 Budget=FSplatPreparedDiskCache::HeaderBytes+3;
 TestTrue(TEXT("Write first entry"),FSplatPreparedDiskCache::Store(Root,KeyA,Budget,A));
 TestTrue(TEXT("Roundtrip"),FSplatPreparedDiskCache::Load(Root,KeyA,Budget,Out) && Out==A);
 TestFalse(TEXT("Reject invalid key"),FSplatPreparedDiskCache::Store(Root,TEXT("../x"),Budget,A));
 TestFalse(TEXT("Reject oversized entry"),FSplatPreparedDiskCache::Store(Root,KeyB,Budget-1,B));
 TestTrue(TEXT("Budget evicts oldest"),FSplatPreparedDiskCache::Store(Root,KeyB,Budget,B));
 TestFalse(TEXT("Old entry evicted"),FSplatPreparedDiskCache::Load(Root,KeyA,Budget,Out));
 TestTrue(TEXT("New entry readable"),FSplatPreparedDiskCache::Load(Root,KeyB,Budget,Out) && Out==B);
 auto& FM=IFileManager::Get();
 const FString File=FSplatPreparedDiskCache::EntryPath(Root,KeyB);
 TUniquePtr<FArchive> W(FM.CreateFileWriter(*File));
 if (W) { uint8 Bad=0; W->Serialize(&Bad,1); W->Close(); W.Reset(); }
 TestFalse(TEXT("Reject truncated entry"),FSplatPreparedDiskCache::Load(Root,KeyB,Budget,Out));
 TestTrue(TEXT("Regenerate corrupt entry"),FSplatPreparedDiskCache::Store(Root,KeyB,Budget,B));
 FM.DeleteDirectory(*Root,false,true);
 return true;
}
#if SPLATVIEWER_WITH_GUWINSTON
#include "GaussianSplatAsset.h"
#if defined(SPLATVIEWER_GUWINSTON_SOURCE_DIGEST)
#include "../GuwinstonPreparedDiskCodec.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGuwinstonDiskCodecTest,"Splatviewer.Streaming.PreparedDiskCodec",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FGuwinstonDiskCodecTest::RunTest(const FString& Parameters) {
 FGaussianSplatCompressedData P;
 P.SplatCount=1;
 P.PackedPositions={1,2,3}; P.PackedColors={4}; P.PackedRotations={5};
 P.PackedScales={6}; P.PackedNormals={7}; P.ScaleCodebook={0.f};
 P.ChunkPositionMins={FVector4f(0,0,0,0)}; P.ChunkPositionMaxs={FVector4f(1,1,1,0)};
 P.BoundsMax=FVector3f(1,1,1);
 TArray<uint8> Bytes;
 TestTrue(TEXT("Encode valid packed streams"),FGuwinstonPreparedDiskCodec::Encode(P,Bytes));
 auto D=FGuwinstonPreparedDiskCodec::Decode(Bytes);
 TestTrue(TEXT("Exact core streams"),D && D->PackedPositions==P.PackedPositions &&
  D->PackedColors==P.PackedColors && D->PackedRotations==P.PackedRotations &&
  D->PackedScales==P.PackedScales && D->PackedNormals==P.PackedNormals && D->bLabImmutablePreparedPayload);
 if (Bytes.Num()>0) {
  Bytes.Pop();
  TestFalse(TEXT("Reject truncated payload"),FGuwinstonPreparedDiskCodec::Decode(Bytes).IsValid());
 }
 P.SplatCount=3000001;
 TestFalse(TEXT("Reject excessive count"),FGuwinstonPreparedDiskCodec::Encode(P,Bytes));
 return true;
}
#endif
#endif
#endif
