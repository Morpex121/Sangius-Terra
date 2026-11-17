// Included by RunePhysicsTestRoom.cpp: exercise the private issuer without exporting authority.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneDescendantIssuerF2c1B,
 "Game.Runes.Physics.FullRoom.DescendantIssuerF2c1B",
 EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneDescendantIssuerF2c1B::RunTest(const FString&)
{
 using namespace RuneRoomSourcePreparation;
 using namespace RuneRoomSparseFracture;
 UWorld* W=UWorld::CreateWorld(EWorldType::Game,false); if(!W) return false;
 auto* R=W->SpawnActor<ARunePhysicsTestRoom>(); if(!R) { W->DestroyWorld(false); return false; }
 const auto Pause=[](){ RuneRoomGeneratedLifecycle::RequestMaintenance();
  if(RuneRoomGeneratedLifecycle::Bank().State()==RuneRoomGeneratedLifecycle::EPhase::AwaitingPause)
   RuneRoomGeneratedLifecycle::Bank().Advance(); };
 const auto Resume=[](){ RuneRoomGeneratedLifecycle::Bank().Advance(); };
 const auto Drop=[&](TUniquePtr<FRuneRoomDescendantTransaction>& Tx){ Pause(); Tx.Reset(); };
 auto B=MakeShared<RuneRoomSparseVoxel::FBudget>(); R->SourceBudget=B;
 auto* P=R->CreateItem(TEXT("lineage"),EMaterialType::Wood,.09,1.1,FVector::ZeroVector);
 if(!P) { W->DestroyWorld(false); return false; }
 P->CancelRoomSource(); P->bRoomSourcePending=true; P->PendingSourceTransform=FTransform::Identity;
 P->PendingGeneratedDescriptor.HalfExtentCm=FVector3f(18,18,75); P->PendingGeneratedDescriptor.Revision=31;
 FPreparation Prep(B); FString Error;
 if(!Prep.BeginGeneratedRoom(*P,P->PendingGeneratedDescriptor,FTransform3f::Identity,P->Material,Error))
 { AddError(Error); W->DestroyWorld(false); return false; }
 int64 Guard=128ll*1024*1024;
 while(Prep.State()!=RuneRoomSourcePreparation::EState::Ready && Guard>0)
 { int32 Used=0; if(!Prep.Pump(257,Used,Error) || !Used) break; Guard-=Used; }
 if(!TestTrue(TEXT("legitimate original certification"),Prep.State()==RuneRoomSourcePreparation::EState::Ready))
 { W->DestroyWorld(false); return false; }
 P->CertifiedSource=Prep.Published(); P->RoomCells=P->CertifiedSource->GetSnapshot(); P->bRoomSourceInvalidated=false;
 const auto Original=P->CertifiedSource->GetOriginalRoot();
 auto* OriginalParent=P;
 TUniquePtr<FRuneRoomDescendantTransaction> Keep[4];
 for(int32 Depth=1;Depth<=4;++Depth)
 {
  Resume();
  FInput I; I.RootCertificate=P->CertifiedSource; I.Snapshot=P->RoomCells; I.Materials=I.RootCertificate->GetMaterials();
  I.OriginM=FVector(I.RootCertificate->GetLatticeCm().Origin)*.01;
  I.CellSizeM=FVector(I.RootCertificate->GetLatticeCm().CellSize)*.01;
  I.Min=I.Max=FIntVector::ZeroValue; I.ProposedEnergyJ=0; I.Seed=Depth;
  if(!TestTrue(TEXT("fresh generation production ticket"),R->IssueFractureRequest(*P,I))) break;
  auto Q=MakeShared<FQueue>(B); FJob J(Q), Replay(Q);
  struct FPauseBeforeJobDestruction { ~FPauseBeforeJobDestruction() {
   RuneRoomGeneratedLifecycle::RequestMaintenance();
   if(RuneRoomGeneratedLifecycle::Bank().State()==RuneRoomGeneratedLifecycle::EPhase::AwaitingPause)
    RuneRoomGeneratedLifecycle::Bank().Advance(); } } JobExit;
  if(!TestTrue(TEXT("production kernel admission"),J.Begin(I))) break;
  TestFalse(TEXT("ticket replay"),Replay.Begin(I)); Guard=JobWork;
  while(J.Status()==EStatus::Running && Guard>0) { int32 Used=0; J.Pump(4096,Used); Guard-=Used; }
  if(!TestTrue(TEXT("sealed production result"),J.Status()==EStatus::Ready && J.Output()->IsProductionPublication())) break;
  // Reservation failure cannot mint children or consume the issuer claim.
  B->FailReservationAfter(0); TestFalse(TEXT("transaction reservation fault"),FRuneRoomDescendantTransaction::Create(*R).IsValid());
  B->FailReservationAfter(INDEX_NONE);
  auto Wrong=W->SpawnActor<ARunePhysicsTestRoom>(); Wrong->SourceBudget=B;
  auto WrongTx=FRuneRoomDescendantTransaction::Create(*Wrong);
  TestFalse(TEXT("wrong Room output denied"),WrongTx->Begin(J.Output())); Drop(WrongTx); Wrong->Destroy(); Resume();
  Keep[Depth-1]=FRuneRoomDescendantTransaction::Create(*R);
  if(!TestTrue(TEXT("private issuer admission"),Keep[Depth-1]->Begin(J.Output()))) break;
  auto Again=FRuneRoomDescendantTransaction::Create(*R);
  TestFalse(TEXT("result issuer replay denied"),Again->Begin(J.Output())); Drop(Again); Resume();
  Keep[Depth-1]->AllowUnmeasuredNativeFixture();
  Guard=JobWork; int32 Turns=0;
  while(!Keep[Depth-1]->IsReady() && !Keep[Depth-1]->HasFailed() && Guard>0 && ++Turns<100000)
  { int32 Used=0; Keep[Depth-1]->Pump(4096,Used); TestTrue(TEXT("combined transaction cap"),Used<=4096); Guard-=Used; }
  if(!TestTrue(TEXT("all hidden certificates ready"),Keep[Depth-1]->IsReady())) break;
  auto* C=Keep[Depth-1]->ChildForTest(0); if(!C) break;
  TestEqual(TEXT("legitimate depth increment"),C->FractureDepth,Depth);
  TestTrue(TEXT("original root distinct from component"),C->CertifiedSource->GetOriginalRoot()==Original && C->RoomCells!=Original);
  TestTrue(TEXT("fresh owner binding"),C->CertifiedSource->IsIssuedFor(*R,*C));
  TestFalse(TEXT("parent certificate cannot impersonate child"),P->CertifiedSource->IsIssuedFor(*R,*C));
  TestTrue(TEXT("unpublished and unpaid"),!C->bActive && !C->bRoomVisualReady && !R->Items.Contains(C) && C->ChargeGameplay==0);
  const auto Valid=[&](){ return C->CertifiedSource->ValidateFracture(C->RoomCells,I.Materials,I.OriginM,I.CellSizeM); };
  TestTrue(TEXT("descendant fracture validation"),Valid());
  TestFalse(TEXT("wrong component/root"),C->CertifiedSource->ValidateFracture(Original,I.Materials,I.OriginM,I.CellSizeM));
  C->Material=EMaterialType::Metal; TestFalse(TEXT("wrong material"),Valid()); C->Material=EMaterialType::Wood;
  ++C->RoomSourceGeneration; TestFalse(TEXT("generation revocation"),Valid()); --C->RoomSourceGeneration;
  P=C; Pause(); Q->ReleaseRetiredSources(); // J/Replay destruct before resume next iteration
 }
 TestEqual(TEXT("required depth-four lineage achieved"),P->FractureDepth,4);
 FInput Last; Last.Snapshot=P->RoomCells; Last.RootCertificate=P->CertifiedSource; Last.Materials=Last.RootCertificate->GetMaterials();
 Last.OriginM=FVector(Last.RootCertificate->GetLatticeCm().Origin)*.01; Last.CellSizeM=FVector(Last.RootCertificate->GetLatticeCm().CellSize)*.01;
 TestFalse(TEXT("depth-five ticket denied"),R->IssueFractureRequest(*P,Last));
 Pause(); for(int32 N=3;N>=0;--N) Drop(Keep[N]);
 Resume();
 {
  FInput I; I.RootCertificate=OriginalParent->CertifiedSource; I.Snapshot=OriginalParent->RoomCells;
  I.Materials=I.RootCertificate->GetMaterials(); I.OriginM=FVector(I.RootCertificate->GetLatticeCm().Origin)*.01;
  I.CellSizeM=FVector(I.RootCertificate->GetLatticeCm().CellSize)*.01; I.Min=I.Max=FIntVector::ZeroValue;
  TestTrue(TEXT("fresh partial-child fault ticket"),R->IssueFractureRequest(*OriginalParent,I));
  auto Q=MakeShared<FQueue>(B); FJob J(Q);
  TestTrue(TEXT("partial-child sealed kernel admission"),J.Begin(I));
  for(int32 Turn=0;Turn<100000 && J.Status()==EStatus::Running;++Turn) { int32 Used=0; J.Pump(4096,Used); }
  if(TestTrue(TEXT("partial-child sealed output"),J.Status()==EStatus::Ready))
  {
   const uint64 Baseline=B->Used(RuneRoomSparseVoxel::EPool::Voxel);
   const auto ParentSource=OriginalParent->RoomCells; const auto ParentCert=OriginalParent->CertifiedSource;
   const int32 PublicCount=R->Items.Num(); const double Paid=R->Ledger.FractureJ;
   auto Tx=FRuneRoomDescendantTransaction::Create(*R);
   TestTrue(TEXT("partial-child issuer admission"),Tx && Tx->Begin(J.Output()));
   if(Tx)
   {
    Tx->AllowUnmeasuredNativeFixture(); Tx->FailAfterFirstChildForTest();
    for(int32 Turn=0;Turn<100000 && !Tx->HasFailed();++Turn) { int32 Used=0; Tx->Pump(4096,Used); }
    TestTrue(TEXT("failure retained after first native child"),Tx->HasFailed() && Tx->SpawnedForTest()==1);
    TestTrue(TEXT("failure does not synchronously rollback"),B->Used(RuneRoomSparseVoxel::EPool::Voxel)>Baseline);
    TestTrue(TEXT("original parent unchanged unpaid"),OriginalParent->RoomCells==ParentSource &&
       OriginalParent->CertifiedSource==ParentCert && R->Items.Num()==PublicCount && R->Ledger.FractureJ==Paid);
    Drop(Tx);
    TestEqual(TEXT("paused rollback voxel baseline restored"),B->Used(RuneRoomSparseVoxel::EPool::Voxel),Baseline);
   }
  }
  Pause(); Q->ReleaseRetiredSources();
 } // kernel destruction occurs while paused

 W->DestroyWorld(false); return true;
}
#endif
