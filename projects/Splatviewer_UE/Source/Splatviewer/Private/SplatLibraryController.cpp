#include "SplatLibraryController.h"
#include "SplatLibraryWidget.h"
#include "SplatXRPawn.h"
#include "SplatLabGameMode.h"
#include "Components/InputComponent.h"
#include "InputCoreTypes.h"
#include "Components/WidgetComponent.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

void ASplatLibraryController::SetupInputComponent() {
 Super::SetupInputComponent();
 if (!InputComponent) return;
 InputComponent->BindAction(TEXT("LibraryToggle"),IE_Pressed,this,&ASplatLibraryController::ToggleLibrary).bConsumeInput=false;
 InputComponent->BindAction(TEXT("LibraryOpen"),IE_Pressed,this,&ASplatLibraryController::OpenSelection).bConsumeInput=false;
 InputComponent->BindAction(TEXT("LibraryParent"),IE_Pressed,this,&ASplatLibraryController::ParentFolder).bConsumeInput=false;
 InputComponent->BindAction(TEXT("LibraryFavorite"),IE_Pressed,this,&ASplatLibraryController::ToggleFavorite).bConsumeInput=false;
 InputComponent->BindAction(TEXT("LibraryFavoritesView"),IE_Pressed,this,&ASplatLibraryController::ToggleFavoritesView).bConsumeInput=false;
 InputComponent->BindAction(TEXT("LibraryOpenCurrent"),IE_Pressed,this,&ASplatLibraryController::OpenCurrent).bConsumeInput=false;
 InputComponent->BindAxis(TEXT("LibraryModifier")).bConsumeInput=false;
 InputComponent->BindAxis(TEXT("LibraryNavigate"),this,&ASplatLibraryController::NavigateAxis).bConsumeInput=false;
 InputComponent->BindAxis(TEXT("LibraryFrame"),this,&ASplatLibraryController::FrameAxis).bConsumeInput=false;
}

void ASplatLibraryController::ToggleLibrary() {
 if (!IsLocalController()) return;
 if (bLibraryOpen) { CloseLibrary(); return; }
 auto* XR=Cast<ASplatXRPawn>(GetPawn());
 if (!Library) {
  Library=CreateWidget<USplatLibraryWidget>(this,USplatLibraryWidget::StaticClass());
  if (!Library) return;
  FString Initial;
  FParse::Value(FCommandLine::Get(),TEXT("Library="),Initial);
  if (Initial.IsEmpty()) {
   if (const auto* Mode=GetWorld()->GetAuthGameMode<ASplatLabGameMode>()) {
    const FString Active=Mode->GetCurrentFolderAssetRef().Directory;
    if (!Active.IsEmpty()) Initial=FPaths::GetPath(Active);
   }
  }
  Library->InitializeLibrary(Initial,XR!=nullptr);
 }
 if (XR) {
  FVector Eye; FRotator View;
  GetPlayerViewPoint(Eye,View);
  const FRotator Yaw(0,View.Yaw,0);
  const FVector Pos=Eye+Yaw.Vector()*150.0;
  PanelActor=GetWorld()->SpawnActor<AActor>();
  if (!PanelActor) return;
  Panel=NewObject<UWidgetComponent>(PanelActor,TEXT("LibraryPanel"));
  PanelActor->AddInstanceComponent(Panel);
  PanelActor->SetRootComponent(Panel);
  Panel->SetWidgetSpace(EWidgetSpace::World);
  Panel->SetDrawSize(FVector2D(1100,760));
  Panel->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  Panel->SetWindowFocusable(false);
  Panel->SetTwoSided(true);
  Panel->RegisterComponent();
  Panel->SetWidget(Library);
  PanelActor->SetActorLocationAndRotation(Pos,FRotator(0,View.Yaw+180.,0));
  PanelActor->SetActorScale3D(FVector(.11));
  // Follow the navigation rig, without locking the tracked head pose.
  PanelActor->AttachToActor(XR,FAttachmentTransformRules::KeepWorldTransform);
 } else {
  Library->AddToViewport(20);
  bShowMouseCursor=true;
  SetInputMode(FInputModeGameAndUI());
  SetIgnoreMoveInput(true);
  SetIgnoreLookInput(true);
 }
 bLibraryOpen=true;
 bNavigateReady=false; bFrameReady=false; // require neutral after opening
 Library->RefreshView();
}

void ASplatLibraryController::CloseLibrary() {
 if (!bLibraryOpen) return;
 bLibraryOpen=false;
 if (!Cast<ASplatXRPawn>(GetPawn())) {
  SetIgnoreMoveInput(false); SetIgnoreLookInput(false);
  bShowMouseCursor=false; SetInputMode(FInputModeGameOnly());
 }
 if (Panel) { Panel->SetWidget(nullptr); Panel=nullptr; }
 if (PanelActor) { PanelActor->Destroy(); PanelActor=nullptr; }
 if (Library) Library->RemoveFromParent();
 bNavigateReady=false; bFrameReady=false;
}

void ASplatLibraryController::OpenSelection() { if (bLibraryOpen && Library) Library->OpenSelected(); }
void ASplatLibraryController::ParentFolder() { if (bLibraryOpen && Library) Library->Parent(); }
void ASplatLibraryController::ToggleFavorite() { if (bLibraryOpen && Library) Library->ToggleFavorite(); }
void ASplatLibraryController::ToggleFavoritesView() { if (bLibraryOpen && Library) Library->Favorites(); }
void ASplatLibraryController::OpenCurrent() { if (bLibraryOpen && Library) Library->OpenCurrent(); }
bool ASplatLibraryController::IsMenuAxisCapture() const {
 return bLibraryOpen && GetInputAnalogKeyState(FKey(FName(TEXT("OculusTouch_Left_Trigger_Axis"))))>.55f;
}
void ASplatLibraryController::NavigateAxis(float V) {
 if (!IsMenuAxisCapture() || !Library || !Cast<ASplatXRPawn>(GetPawn())) { bNavigateReady=false; return; }
 if (FMath::Abs(V)<.3f) bNavigateReady=true;
 else if (bNavigateReady && FMath::Abs(V)>.7f) {
  bNavigateReady=false;
  if (V>0) Library->Previous(); else Library->Next();
 }
}
void ASplatLibraryController::FrameAxis(float V) {
 if (!IsMenuAxisCapture() || !Library || !Cast<ASplatXRPawn>(GetPawn())) { bFrameReady=false; return; }
 if (FMath::Abs(V)<.3f) bFrameReady=true;
 else if (bFrameReady && FMath::Abs(V)>.7f) {
  bFrameReady=false;
  if (V>0) Library->NextFrame(); else Library->PreviousFrame();
 }
}
void ASplatLibraryController::EndPlay(const EEndPlayReason::Type Reason) {
 CloseLibrary();
 Library=nullptr;
 Super::EndPlay(Reason);
}
