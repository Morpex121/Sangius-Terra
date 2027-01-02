// Inside FTerraWholeWorldTest. A dedicated disposable game profile, never a player slot.
if(Stage==0)
{
    if(Expected!=0 || !F->CanSimulate()) return false;
    auto* Reservoir=URuneShallowWaterSubsystem::Get(W);
    auto* Lake=Reservoir && Reservoir->ReservoirClock.IsValid() ?
        Cast<AStTerrainLakeVolume>(Reservoir->ReservoirClock->GetOwner()) : nullptr;
    auto* Granite=Find(TEXT("TT3_Granite"));
    if(!Lake || !Granite || !F->Links) return false;
    struct FSeries
    {
        FString Csv=TEXT("scenario,frame,wall_ms,GT_ms,RT_ms,GPU_ms,RAM_MiB,live,rest,substeps,calls_wake,inspected,hits,csr,vector_batches,ars_calls,ars_us,ars_collected,ars_visible,load,p95_ms,drive_J,work_J,save_ms,backlog_s,water_kg,density_us,forces_us,resolve_us,sleep_us,wake_us,maintenance_us\n");
        double Time=0.;
        int32 Frame=-45;
        int32 Scale=1;
    };
    auto Run=MakeShared<FSeries>();
    // Hold physical stimulus time fixed when comparing 30 and 60 Hz.
    // Use -UseFixedTimeStep -fps=<Hz> for the equal-duration oracle.
    int32 ProfileHz=30;
    FParse::Value(FCommandLine::Get(),TEXT("TerraProfileHz="),ProfileHz);
    if(ProfileHz!=30 && ProfileHz!=60) return false;
    Run->Scale=ProfileHz/30;
    Run->Frame=-45*Run->Scale;
    Run->Csv.Reserve(240000*Run->Scale);
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
        [this,Run,World=TWeakObjectPtr<UWorld>(W),Water=TWeakObjectPtr<AStTerrainLakeVolume>(Lake),
         Stone=TWeakObjectPtr<AActor>(Granite),Lab=TWeakObjectPtr<APlayableLabDirector>(*Director)]()
    {
        auto* Scene=World.Get();
        auto* Frame=Scene?FTerraWorldFrame::Get(Scene):nullptr;
        auto* Flow=Scene?URuneShallowWaterSubsystem::Get(Scene):nullptr;
        if(!Frame || !Frame->CanSimulate() || !Flow || !Water.IsValid() || !Lab.IsValid())
        { AddError(TEXT("lost profile world"));return true; }
        auto& L=*Frame->Links;
        auto& Core=Flow->SphCore();
        auto* Gov=Scene->GetSubsystem<USimLoadGovernorSubsystem>();
        const int32 Scale=Run->Scale;
        const int32 Span=180*Scale;
        const int32 Index=Run->Frame++;
        const double Now=FPlatformTime::Seconds();
        const double WallMs=(Now-Run->Time)*1000.;
        Run->Time=Now;
        if(Index<0) return false;
        const int32 Phase=Index/Span, N=Index%Span;
        double SaveMs=0.;
        if(Phase==1 && N%(30*Scale)==0)
        {
            const auto Center=Core.GetVolume().Bounds.GetCenter();
            const FVector Hit(Center.X,Center.Y,Core.GetVolume().SurfaceZCm);
            if(!Water->ApplyLocalThermalRune(ERuneId::Fehu,Hit,FVector::DownVector,.2f))
            { AddError(TEXT("profile Fehu failed"));return true; }
            Flow->WakeOnFieldDeposit(Scene,Hit,2.f*Core.Params.WakeFieldEnergyJ);
        }
        if(Phase==2 && !N) { L.LabDrive.Enabled=true; L.bLabHeating=true; }
        if(Phase==2 && N==150*Scale) L.bLabHeating=false;
        if(Phase==3)
        {
            Scene->GetFirstPlayerController()->SetControlRotation(FRotator(-15.,2.*N/Scale,0.));
            if(N==30*Scale)
            {
                auto* Rock=Stone.Get();
                auto* Body=Rock?Cast<UPrimitiveComponent>(Rock->GetRootComponent()):nullptr;
                if(!Body){AddError(TEXT("no profile rock"));return true;}
                if(!Body->IsSimulatingPhysics()) Body->SetSimulatePhysics(true);
                Body->SetPhysicsAngularVelocityInRadians(FVector(0,0,.2));
                MaterialLabSliceBody::FSliceCutLedger Ledger;
                TArray<AActor*> Parts;
                SliceRouter::FCutWork Work;
                Work.LimitJ=1.;
                if(!SliceRouter::TrySlice(Rock,Rock->GetActorLocation(),FVector::UpVector,11.f,&Ledger,&Parts,&Work)
                   || Work.bRejected || Parts.Num()<2) {AddError(TEXT("profile slice failed"));return true;}
                const double Residual=Ledger.MSrcKg-Ledger.MPiecesKg-Ledger.MChipsKg-Ledger.MDustKg;
                UE_LOG(LogTemp,Display,TEXT("CE1_SLICE kg=%.9g residual=%.9g dust=%.9g energy_before=%.9g after=%.9g budget=%.9g"),
                    Ledger.MSrcKg,Residual,Ledger.MDustKg,Ledger.KineticBeforeJ,Ledger.KineticAfterJ,Work.LimitJ);
                if(!(Ledger.MSrcKg>0 && FMath::Abs(Residual)<1.e-6*Ledger.MSrcKg &&
                     Ledger.KineticAfterJ<=(Ledger.KineticBeforeJ+Work.LimitJ)*(1.+1.e-9)))
                { AddError(TEXT("profile slice mass or work budget"));return true; }
            }
            if(N==120*Scale)
            {
                const double Start=FPlatformTime::Seconds();
                const bool AsyncSave=FParse::Param(FCommandLine::Get(),TEXT("TerraAsyncSave"));
                if(!(AsyncSave?Lab->RequestWorldSnapshot():Lab->SaveJournalForPlayer())) {AddError(TEXT("profile save failed"));return true;}
                SaveMs=(FPlatformTime::Seconds()-Start)*1000.;
            }
        }
        double Total=Core.GetVolume().MassKg+Water->GetLocalThermalMassKg();
        for(const auto& P:Core.GetParticles()) Total+=P.MassKg;
        const auto& T=Core.Work();
        Run->Csv+=FString::Printf(TEXT("%d,%d,%.5f,%.5f,%.5f,%.5f,%.3f,%d,%d,%lld,%lld,%lld,%lld,%lld,%lld,%lld,%.3f,%d,%d,%d,%.5f,%.6f,%.6f,%.5f,%.10f,%.9f,%.3f,%.3f,%.3f,%.3f,%.3f,%.3f\n"),
            Phase,N,WallMs,FPlatformTime::ToMilliseconds(GGameThreadTime),FPlatformTime::ToMilliseconds(GRenderThreadTime),
            FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles()),double(FPlatformMemory::GetStats().UsedPhysical)/1048576.,
            Core.ParticleCount(),Core.SleepReceiptCount(),T.Substeps,T.Wakes,T.Scanned,T.Hits,Core.RowReuseCount(),Core.VectorBatches(),
            L.ProfileQueries,L.ProfileSeconds*1.e6,L.ProfileCollected,L.Wanted.Num(),Gov?Gov->GetLevel():-1,Gov?Gov->GetP95Ms():0.f,
            L.LabDrive.Heat,L.LabDrive.Work,SaveMs,Core.LiquidBacklogS(),Total,
            T.DensitySec*1.e6,T.ForceSec*1.e6,T.BoundarySec*1.e6,T.SleepSec*1.e6,T.WakeSec*1.e6,T.IndexSec*1.e6);
        if(Index+1<4*Span) return false;
        TestTrue(TEXT("physical work and save"),Frame->Revision()==1 && L.LabDrive.Work>0. && T.Substeps>0 && L.ProfileQueries>0);
        TestTrue(TEXT("raw profile"),FFileHelper::SaveStringToFile(Run->Csv,*(FPaths::ProjectSavedDir()/TEXT("TerraProfile.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
        return true;
    }));
    return true;
}
