#pragma once
#include "CoreMinimal.h"

// Pull the virtual world via the tracked controller by moving the XR rig,
// not the Gaussian asset. Hand poses must be in rig-local tracking space.
struct FTriggerNavigation {
 bool bActive=false, bRotation=false;
 FVector Pivot=FVector::ZeroVector;
 FQuat StartHand=FQuat::Identity, RotationHand=FQuat::Identity, RigRotation=FQuat::Identity;
 void Reset() { bActive=false; bRotation=false; }
 bool Update(const FTransform& Rig,const FTransform& Hand,double ThresholdDeg,FTransform& Out) {
  if (Rig.ContainsNaN() || Hand.ContainsNaN() || !Rig.GetRotation().IsNormalized() ||
      !Hand.GetRotation().IsNormalized() || !Rig.GetScale3D().Equals(FVector::OneVector,1.e-5) ||
      !FMath::IsFinite(ThresholdDeg) || ThresholdDeg<1 || ThresholdDeg>90) { Reset(); return false; }
  if (!bActive) {
   bActive=true; bRotation=false; StartHand=Hand.GetRotation();
   RigRotation=Rig.GetRotation(); Pivot=Rig.TransformPosition(Hand.GetLocation());
   return false;
  }
  if (!bRotation && FMath::RadiansToDegrees(StartHand.AngularDistance(Hand.GetRotation()))>=ThresholdDeg) {
   // Rebase at entry: no snap when crossing the angular limit.
   bRotation=true; RotationHand=Hand.GetRotation(); RigRotation=Rig.GetRotation();
  }
  const FQuat Q=bRotation?(RigRotation*RotationHand*Hand.GetRotation().Inverse()).GetNormalized():RigRotation;
  Out=FTransform(Q,Pivot-Q.RotateVector(Hand.GetLocation()),FVector::OneVector);
  if (Out.ContainsNaN()) { Reset(); return false; }
  return true;
 }
};
