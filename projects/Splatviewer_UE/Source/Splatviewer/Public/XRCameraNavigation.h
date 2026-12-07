#pragma once
#include "CoreMinimal.h"
#include "AdaptivePoseFilter.h"

// Navigation moves the tracking rig, never the scene or skeletal reference.
// Hand poses are relative to the rig (including tracking-origin offset).
// Keeping the grabbed point stationary in world space requires the inverse
// hand motion. Using world-space samples would feed our own motion back in.
struct FXRCameraNavigation {
 enum class EMode : uint8 { Idle, Translate, Rotate, Suspended };
 EMode Mode=EMode::Idle;
 FTransform StartRig=FTransform::Identity, StartHand=FTransform::Identity;
 FAdaptivePoseFilter Filter;
 bool bGrip=false,bTrigger=false;
 double Press=.55,Release=.35;
 bool bSmoothRotation=true;
 bool IsActive() const { return bGrip || bTrigger; }

 static bool Solve(EMode M,const FTransform& Rig,const FTransform& Initial,
                   const FTransform& Hand,FTransform& Out) {
  if ((M!=EMode::Translate && M!=EMode::Rotate) || Rig.ContainsNaN() ||
      Initial.ContainsNaN() || Hand.ContainsNaN() ||
      !Rig.GetScale3D().Equals(FVector::OneVector,1.e-6) ||
      !Rig.GetRotation().IsNormalized() || !Initial.GetRotation().IsNormalized() ||
      !Hand.GetRotation().IsNormalized()) return false;
  const FQuat R=M==EMode::Rotate?
   (Rig.GetRotation()*Initial.GetRotation()*Hand.GetRotation().Inverse()).GetNormalized():
   Rig.GetRotation();
  const FVector Pivot=Rig.TransformPosition(Initial.GetLocation());
  Out=FTransform(R,Pivot-R.RotateVector(Hand.GetLocation()),FVector::OneVector);
  return !Out.ContainsNaN();
 }

 bool Update(double Dt,bool bTracked,double Grip,double Trigger,
             const FTransform& LocalHand,const FTransform& AppliedRig,FTransform& Out) {
  auto Held=[this](bool Old,double V) { return FMath::IsFinite(V) && V>=(Old?Release:Press); };
  bGrip=Held(bGrip,Grip); bTrigger=Held(bTrigger,Trigger);
  if (!IsActive()) { Mode=EMode::Idle; Filter.Reset(); return false; }
  const EMode Desired=bGrip?EMode::Translate:EMode::Rotate; // grip wins
  if (!bTracked || !FMath::IsFinite(Dt) || Dt<=0 || Dt>.15 ||
      LocalHand.ContainsNaN() || AppliedRig.ContainsNaN() ||
      !LocalHand.GetRotation().IsNormalized() ||
      !AppliedRig.GetRotation().IsNormalized() ||
      !AppliedRig.GetScale3D().Equals(FVector::OneVector,1.e-6)) {
   Mode=EMode::Suspended; Filter.Reset(); return false;
  }
  if (Desired!=Mode) Filter.Reset();
  FTransform Filtered;
  if (!Filter.Update(LocalHand,Dt,Filtered)) {
   Mode=EMode::Suspended; Filter.Reset(); return false;
  }
  // Keep the real controller position as pivot, even when smoothing rotation.
  FTransform Hand=LocalHand;
  if (Desired==EMode::Rotate && bSmoothRotation) Hand.SetRotation(Filtered.GetRotation());
  if (Desired!=Mode) {
   StartRig=AppliedRig; StartHand=Hand; Mode=Desired;
   return false; // no jump at press, mode change or tracking recovery
  }
  if (!Solve(Mode,StartRig,StartHand,Hand,Out)) {
   Mode=EMode::Suspended; Filter.Reset(); return false;
  }
  return true;
 }
};
