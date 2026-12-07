#include "SceneCameraClutch.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSceneCameraClutchTest,"Splatviewer.XR.CameraClutch",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FSceneCameraClutchTest::RunTest(const FString& Parameters) {
 FSceneCameraClutch C;
 const double Dt=1./90.;
 const FTransform Start(FRotator(12.,35.,-9.).Quaternion(),FVector(100.,-40.,170.));
 const FTransform HandStart(FRotator(-15.,12.,8.).Quaternion(),FVector(30.,22.,-18.));
 FTransform Rig=Start, Hand=HandStart, Out;
 auto Step=[&](bool A,bool B,bool Tracked=true,bool Blocked=false) {
  const bool Changed=C.Update(Dt,A,B,Blocked,Tracked,Hand,Rig,Out);
  if (Changed) Rig=Out;
  return Changed;
 };
 TestFalse(TEXT("Held at startup requires release"),Step(true,false));
 TestFalse(TEXT("Release arms navigation"),Step(false,false));
 TestFalse(TEXT("A press does not jump"),Step(true,false));
 Hand.AddToTranslation(FVector(3.,-4.,5.));
 TestTrue(TEXT("A moves rig along all three axes"),Step(true,false));
 TestTrue(TEXT("A keeps original orientation"),Rig.GetRotation().Equals(Start.GetRotation(),1.e-6));
 TestTrue(TEXT("Inverse translation anchors hand world point"),
    Rig.TransformPosition(Hand.GetLocation()).Equals(Start.TransformPosition(HandStart.GetLocation()),1.e-5));
 const FTransform Translated=Rig;
 TestTrue(TEXT("Stationary hand remains valid"),Step(true,false));
 TestTrue(TEXT("No camera feedback or drift"),Rig.Equals(Translated,1.e-6));
 TestFalse(TEXT("Release ends translation"),Step(false,false));
 TestFalse(TEXT("B press does not jump"),Step(false,true));
 const FVector Pivot=Rig.TransformPosition(Hand.GetLocation());
 const FQuat WorldHandAtPress=Rig.TransformRotation(Hand.GetRotation());
 const FVector InitialLocalPivot=Hand.GetLocation();
 Hand.SetRotation((FRotator(8.,10.,-7.).Quaternion()*Hand.GetRotation()).GetNormalized());
 TestTrue(TEXT("B rotates all axes"),Step(false,true));
 TestTrue(TEXT("Rotation holds the fixed controller pivot"),
    Rig.TransformPosition(InitialLocalPivot).Equals(Pivot,1.e-5));
 TestTrue(TEXT("Inverse rotation anchors hand orientation"),
    Rig.TransformRotation(Hand.GetRotation()).Equals(WorldHandAtPress,1.e-6));
 const FTransform Rotated=Rig;
 Hand.AddToTranslation(FVector(2.,2.,-2.));
 TestTrue(TEXT("B ignores hand translation"),Step(false,true));
 TestTrue(TEXT("Rotation does not translate pivot"),Rig.Equals(Rotated,1.e-6));
 TestFalse(TEXT("A+B ambiguous gesture suspended"),Step(true,true));
 TestFalse(TEXT("Release both before changing mode"),Step(false,true));
 TestFalse(TEXT("Neutral rearms"),Step(false,false));
 TestFalse(TEXT("New A starts without jump"),Step(true,false));
 TestFalse(TEXT("Tracking loss suspends"),Step(true,false,false));
 TestFalse(TEXT("Recovery while held cannot jump"),Step(true,false,true));
 TestFalse(TEXT("Neutral rearms again"),Step(false,false));
 TestFalse(TEXT("New A begins"),Step(true,false));
 Hand.AddToTranslation(FVector(1000.,0.,0.));
 TestFalse(TEXT("Tracking discontinuity rejected"),Step(true,false));
 TestTrue(TEXT("Rig remains at last valid transform"),Rig.Equals(Rotated,1.e-6));
 TestFalse(TEXT("Menu suppresses navigation"),Step(false,false,true,true));
 TestFalse(TEXT("Held on close requires release"),Step(true,false));
 return true;
}
#endif
