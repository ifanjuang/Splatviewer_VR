#include "XRCameraNavigation.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FXRCameraPivotTest,"Splatviewer.XR.CameraNavigation.Pivot",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FXRCameraPivotTest::RunTest(const FString& Parameters) {
 using M=FXRCameraNavigation::EMode;
 const FTransform Rig(FRotator(19,41,12).Quaternion(),FVector(100,-80,50));
 const FTransform Initial(FRotator(5,20,11).Quaternion(),FVector(20,30,120));
 const FTransform Hand(FRotator(38,-10,49).Quaternion(),FVector(40,-8,140));
 FTransform Out;
 const FVector Pivot=Rig.TransformPosition(Initial.GetLocation());
 TestTrue(TEXT("Translate solve"),FXRCameraNavigation::Solve(M::Translate,Rig,Initial,Hand,Out));
 TestTrue(TEXT("Translation holds world controller point"),Out.TransformPosition(Hand.GetLocation()).Equals(Pivot,1.e-6));
 TestTrue(TEXT("Grip never rotates rig"),Out.GetRotation().Equals(Rig.GetRotation(),1.e-6));
 TestTrue(TEXT("Grip inverse XYZ displacement"),Out.GetLocation().Equals(Rig.GetLocation()+
   Rig.GetRotation().RotateVector(Initial.GetLocation()-Hand.GetLocation()),1.e-6));
 TestTrue(TEXT("Rotate solve"),FXRCameraNavigation::Solve(M::Rotate,Rig,Initial,Hand,Out));
 TestTrue(TEXT("Controller pivot fixed"),Out.TransformPosition(Hand.GetLocation()).Equals(Pivot,1.e-6));
 TestTrue(TEXT("Full quaternion composition holds controller orientation"),
   (Out.GetRotation()*Hand.GetRotation()).Equals(Rig.GetRotation()*Initial.GetRotation(),1.e-6));
 TestTrue(TEXT("Navigation never scales world"),Out.GetScale3D().Equals(FVector::OneVector));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FXRCameraGestureTest,"Splatviewer.XR.CameraNavigation.Transitions",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FXRCameraGestureTest::RunTest(const FString& Parameters) {
 FXRCameraNavigation N;
 N.bSmoothRotation=false;
 FTransform Rig=FTransform::Identity,Hand(FQuat::Identity,FVector(20,30,120)),Out;
 auto Step=[&](double Grip,double Trigger,bool bTracked=true) {
  const bool bApply=N.Update(1./90.,bTracked,Grip,Trigger,Hand,Rig,Out);
  if (bApply) Rig=Out;
  return bApply;
 };
 TestFalse(TEXT("Grip press rebases"),Step(.8,0));
 Hand.AddToTranslation(FVector(1,2,-1));
 TestTrue(TEXT("XYZ translation"),Step(.8,0));
 TestTrue(TEXT("Inverse camera translation"),Rig.GetLocation().Equals(FVector(-1,-2,1),1.e-6));
 const FTransform AfterGrip=Rig;
 TestFalse(TEXT("Grip release and trigger press rebase"),Step(0,.8));
 TestTrue(TEXT("No jump on transition"),Rig.Equals(AfterGrip));
 Hand.SetRotation(FRotator(1,2,3).Quaternion());
 TestTrue(TEXT("Trigger rotates"),Step(0,.8));
 TestFalse(TEXT("Tracking loss freezes"),Step(0,.8,false));
 const FTransform BeforeRecovery=Rig;
 Hand.AddToTranslation(FVector(60,0,0));
 TestFalse(TEXT("Tracking recovery rebases"),Step(0,.8));
 TestTrue(TEXT("No recovery jump"),Rig.Equals(BeforeRecovery));
 TestFalse(TEXT("Grip overrides trigger and rebases"),Step(.8,.8));
 TestFalse(TEXT("Release ends navigation"),Step(0,0));
 TestFalse(TEXT("Inactive"),N.IsActive());
 return true;
}
#endif
