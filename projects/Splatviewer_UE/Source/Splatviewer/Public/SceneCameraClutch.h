#pragma once
#include "CoreMinimal.h"

// Game-thread rigid camera-rig clutch. All hand measurements are relative to
// the moving rig; never feed world hand deltas back into the camera transform.
// A: inverse XYZ translation. B: inverse full quaternion rotation about the
// controller's world position at press. The scene itself is never transformed.
struct FSceneCameraClutch {
 enum class EMode : uint8 { Idle, Translate, Rotate };
 EMode Mode=EMode::Idle;
 bool bRequireRelease=true;
 FTransform StartRig=FTransform::Identity, StartHand=FTransform::Identity;
 FTransform LastRig=FTransform::Identity, LastHand=FTransform::Identity;
 FVector Pivot=FVector::ZeroVector;

 void Suspend() { Mode=EMode::Idle; bRequireRelease=true; }
 static bool Rigid(const FTransform& T) {
  return !T.ContainsNaN() && T.GetScale3D().Equals(FVector::OneVector,1.e-4)
   && FMath::Abs(T.GetRotation().SizeSquared()-1.0)<1.e-4;
 }
 bool Update(double Dt,bool A,bool B,bool bBlocked,bool bTracked,
             const FTransform& HandLocal,const FTransform& Rig,FTransform& Out) {
  if (bBlocked) { Suspend(); return false; }
  if (!A && !B) { Mode=EMode::Idle; bRequireRelease=false; return false; }
  if ((A && B) || !bTracked || !FMath::IsFinite(Dt) || Dt<=0 || Dt>.15
      || !Rigid(HandLocal) || !Rigid(Rig)) { Suspend(); return false; }
  if (bRequireRelease) return false;
  const EMode Desired=A?EMode::Translate:EMode::Rotate;
  if (Mode==EMode::Idle) {
   Mode=Desired;
   StartRig=LastRig=Rig; StartHand=LastHand=HandLocal;
   Pivot=Rig.TransformPosition(HandLocal.GetLocation());
   return false; // no jump at press
  }
  if (Mode!=Desired || !Rig.Equals(LastRig,1.e-3)) { Suspend(); return false; }
  // Reject tracking discontinuities rather than teleporting the camera.
  if (FVector::Dist(LastHand.GetLocation(),HandLocal.GetLocation())>1500.*Dt+2.
     || LastHand.GetRotation().AngularDistance(HandLocal.GetRotation())>35.*Dt+.05) {
   Suspend(); return false;
  }
  const FQuat R0=StartRig.GetRotation();
  if (Mode==EMode::Translate) {
   const FVector Offset=R0.RotateVector(StartHand.GetLocation()-HandLocal.GetLocation());
   Out=FTransform(R0,StartRig.GetLocation()+Offset,FVector::OneVector);
  } else {
   const FQuat LocalInverse=(StartHand.GetRotation()*HandLocal.GetRotation().Inverse()).GetNormalized();
   const FQuat WorldInverse=(R0*LocalInverse*R0.Inverse()).GetNormalized();
   Out=FTransform((WorldInverse*R0).GetNormalized(),
       Pivot+WorldInverse.RotateVector(StartRig.GetLocation()-Pivot),FVector::OneVector);
  }
  if (!Rigid(Out)) { Suspend(); return false; }
  LastRig=Out; LastHand=HandLocal;
  return true;
 }
};
