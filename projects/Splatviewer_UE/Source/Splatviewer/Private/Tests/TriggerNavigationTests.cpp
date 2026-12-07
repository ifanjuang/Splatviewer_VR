#include "TriggerNavigation.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTriggerNavigationTest,"Splatviewer.XR.TriggerNavigation",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTriggerNavigationTest::RunTest(const FString& Parameters) {
 FTriggerNavigation N;
 FTransform Rig=FTransform::Identity, Out;
 FTransform Hand(FQuat::Identity,FVector(30,10,20));
 TestFalse(TEXT("Press captures pivot"),N.Update(Rig,Hand,15,Out));
 const FVector Pivot=Hand.GetLocation();
 Hand.SetLocation(FVector(40,20,30));
 Hand.SetRotation(FQuat(FVector::UpVector,FMath::DegreesToRadians(10.0)));
 TestTrue(TEXT("Translate below threshold"),N.Update(Rig,Hand,15,Out));
 TestTrue(TEXT("XYZ inverse translation"),Out.GetLocation().Equals(FVector(-10,-10,-10),1.e-6));
 TestTrue(TEXT("No rotation below limit"),Out.GetRotation().Equals(FQuat::Identity,1.e-6));
 Rig=Out;
 Hand.SetRotation(FQuat(FVector::UpVector,FMath::DegreesToRadians(20.0)));
 TestTrue(TEXT("Cross threshold"),N.Update(Rig,Hand,15,Out));
 TestTrue(TEXT("No rotation snap"),Out.Equals(Rig,1.e-6));
 Rig=Out;
 Hand.SetRotation((FQuat(FVector::ForwardVector,.2)*FQuat(FVector::UpVector,.5)).GetNormalized());
 TestTrue(TEXT("Rotate freely in 3D"),N.Update(Rig,Hand,15,Out));
 TestFalse(TEXT("Rotation enabled"),Out.GetRotation().Equals(Rig.GetRotation(),1.e-6));
 TestTrue(TEXT("Controller remains fixed world pivot"),Out.TransformPosition(Hand.GetLocation()).Equals(Pivot,1.e-6));
 N.Reset();
 TestFalse(TEXT("Release and repress rebases"),N.Update(Out,Hand,15,Rig));
 return true;
}
#endif
