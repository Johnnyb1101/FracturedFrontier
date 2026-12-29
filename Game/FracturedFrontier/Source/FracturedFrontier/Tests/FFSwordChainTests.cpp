#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

namespace
{
    constexpr float LightWindup = .18f;
    constexpr float LightActive = .14f;
    constexpr float LightRecovery = .32f;
    constexpr double LightDuration = .64;
    const FVector ContactLocation(145., 0., 0.);
    const FVector OutOfReach(400., 0., 0.);

    struct FReceivedChainCut
    {
        EFFCombatResult Result;
        FFFSwordContact Contact;
    };

    struct FFFSwordChainDuel
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UFFCombatComponent* Player = nullptr;
        UFFCombatComponent* Warden = nullptr;
        TArray<FReceivedChainCut> Contacts;

        ~FFFSwordChainDuel()
        {
            if (World) { World->DestroyWorld(false); }
        }

        bool Initialize(FAutomationTestBase& Test)
        {
            if (!Test.TestNotNull(TEXT("Isolated world"), World)) { return false; }
            auto* Hero = World->SpawnActor<ACharacter>();
            auto* Rival = World->SpawnActor<ACharacter>(ContactLocation, FRotator(0., 180., 0.));
            if (!Test.TestNotNull(TEXT("Player pawn"), Hero) || !Test.TestNotNull(TEXT("Warden pawn"), Rival))
            {
                return false;
            }
            Player = NewObject<UFFCombatComponent>(Hero);
            Player->RegisterComponent();
            Warden = NewObject<UFFCombatComponent>(Rival);
            Warden->ConfigureWarden();
            Warden->RegisterComponent();
            Warden->OnSwordContact.AddLambda([this](EFFCombatResult Result, const FFFSwordContact& Contact)
            {
                Contacts.Add({Result, Contact});
            });
            return true;
        }

        void Reset(const FVector& Target)
        {
            Player->ResetCombat();
            Warden->ResetCombat();
            Player->GetOwner()->SetActorLocation(FVector::ZeroVector);
            Warden->GetOwner()->SetActorLocation(Target);
            Contacts.Reset();
        }

        void Advance(float Seconds)
        {
            World->TimeSeconds += Seconds;
            Player->TickComponent(Seconds, LEVELTICK_All, &Player->PrimaryComponentTick);
            Warden->TickComponent(Seconds, LEVELTICK_All, &Warden->PrimaryComponentTick);
        }

        void AdvanceAtRate(double Seconds, int32 Rate)
        {
            const double FrameTime = Rate ? 1. / Rate : .5;
            while (Seconds > 0.)
            {
                const double Step = FMath::Min(Seconds, FrameTime);
                Advance(static_cast<float>(Step));
                Seconds -= Step;
            }
        }

        bool StartCut(EFFLightCut Cut) const
        {
            return Player->TryAttack(false) && Player->GetLightCut() == Cut;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordChainContactTest, "FracturedFrontier.Combat.SwordChain.Contact",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordChainContactTest::RunTest(const FString& Parameters)
{
    FFFSwordChainDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    const EFFLightCut Cuts[] = {EFFLightCut::Opening, EFFLightCut::Reverse, EFFLightCut::Descending};
    TestEqual(TEXT("Player sword reach"), Duel.Player->GetReach(), 160.f);
    for (int32 Index = 0; Index < UE_ARRAY_COUNT(Cuts); ++Index)
    {
        const FString Cut = FString::Printf(TEXT("Cut %d"), Index + 1);
        const float Stamina = Duel.Player->GetStamina();
        if (!TestTrue(Cut + TEXT(" starts in order"), Duel.StartCut(Cuts[Index]))) { return false; }
        TestEqual(Cut + TEXT(" spends 22 stamina"), Duel.Player->GetStamina(), Stamina - 22.f);
        TestTrue(Cut + TEXT(" commits to windup"), Duel.Player->GetPhase() == EFFCombatPhase::Windup);
        TestFalse(Cut + TEXT(" cannot restart in windup"), Duel.Player->TryAttack());

        FVector Base, StartTip, EndTip;
        Duel.Player->GetBladeEndpoints(Base, StartTip);
        Duel.Advance(LightWindup);
        TestTrue(Cut + TEXT(" enters active without striking early"),
            Duel.Player->GetPhase() == EFFCombatPhase::Active && Duel.Contacts.Num() == Index);
        TestFalse(Cut + TEXT(" cannot restart in active"), Duel.Player->TryAttack());
        Duel.Advance(LightActive);
        Duel.Player->GetBladeEndpoints(Base, EndTip);

        const FVector Chest(0., 0., 12.);
        const double LateralTravel = 160. * FMath::Sin(FMath::DegreesToRadians(60.));
        FVector StartOffset(80., LateralTravel, 0.);
        if (Cuts[Index] == EFFLightCut::Reverse)
        {
            const double Rise = FMath::DegreesToRadians(48.);
            StartOffset.Y = -LateralTravel * FMath::Cos(Rise);
            StartOffset.Z = -LateralTravel * FMath::Sin(Rise);
        }
        else if (Cuts[Index] == EFFLightCut::Descending)
        {
            StartOffset.Y = 0.;
            StartOffset.Z = LateralTravel;
        }
        TestTrue(Cut + TEXT(" starts at the expected side and height"),
            StartTip.Equals(Chest + StartOffset, .1));
        FVector EndOffset(StartOffset.X, -StartOffset.Y, -StartOffset.Z);
        if (Cuts[Index] == EFFLightCut::Descending)
        {
            const double Finish = FMath::DegreesToRadians(36.);
            EndOffset = 160. * FVector(FMath::Cos(Finish), 0., -FMath::Sin(Finish));
        }
        TestTrue(Cut + TEXT(" finishes at the expected side and height"), EndTip.Equals(Chest + EndOffset, .1));
        if (TestTrue(Cut + TEXT(" delivers one blade hit"),
            Duel.Contacts.Num() == Index + 1 && Duel.Contacts.Last().Result == EFFCombatResult::Hit))
        {
            const auto& Contact = Duel.Contacts.Last().Contact;
            if (Cuts[Index] == EFFLightCut::Descending)
            {
                TestTrue(TEXT("Descending contact comes from above in the forward plane"),
                    Contact.Tip.Z > Chest.Z && FMath::Abs(Contact.Tip.Y) < .1);
            }
            else
            {
                TestTrue(Cut + TEXT(" reaches a centered target before crossing its centerline"),
                    StartOffset.Y * Contact.Tip.Y > 0.);
            }
        }
        TestEqual(Cut + TEXT(" deals 24 damage"), Duel.Warden->GetHealth(), 100.f - 24.f * (Index + 1));
        TestTrue(Cut + TEXT(" leaves the Warden free to attack"), Duel.Warden->IsIdle());

        Duel.Advance(LightRecovery - .001f);
        TestTrue(Cut + TEXT(" stays committed through recovery"),
            Duel.Player->GetPhase() == EFFCombatPhase::Recovery && Duel.Player->GetLightCut() == Cuts[Index]);
        TestFalse(Cut + TEXT(" cannot restart during recovery"), Duel.Player->TryAttack());
        Duel.Advance(.002f);
        TestTrue(Cut + TEXT(" returns to idle after recovery without replaying a press"),
            Duel.Player->IsIdle() && Duel.Player->GetLightCut() == EFFLightCut::None);
        TestEqual(Cut + TEXT(" cannot hit twice"), Duel.Contacts.Num(), Index + 1);
    }
    TestTrue(TEXT("A fourth light wraps to opening"), Duel.StartCut(EFFLightCut::Opening));

    Duel.Reset(OutOfReach);
    for (const EFFLightCut Cut : {EFFLightCut::Opening, EFFLightCut::Reverse})
    {
        TestTrue(TEXT("Prime the overhead cut out of reach"), Duel.StartCut(Cut));
        Duel.Advance(.641f);
    }
    Duel.Warden->GetOwner()->SetActorLocation(ContactLocation + FVector(0., 65., 0.));
    TestTrue(TEXT("Start the overhead cut with a target to the side"), Duel.StartCut(EFFLightCut::Descending));
    Duel.AdvanceAtRate(LightWindup + LightActive, 60);
    TestTrue(TEXT("Overhead misses a nearby target outside the forward plane"), Duel.Contacts.IsEmpty());
    TestEqual(TEXT("Off-center target takes no damage"), Duel.Warden->GetHealth(), 100.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordChainWindowTest, "FracturedFrontier.Combat.SwordChain.Window",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordChainWindowTest::RunTest(const FString& Parameters)
{
    FFFSwordChainDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    for (const int32 Rate : {30, 60, 120, 0})
    {
        for (const int32 IdleMs : {299, 300, 301})
        {
            const FString Timing = Rate ? FString::Printf(TEXT("%d FPS"), Rate) : TEXT("500 ms frames");
            const FString Case = FString::Printf(TEXT("%d ms after recovery at %s"), IdleMs, *Timing);
            Duel.Reset(OutOfReach);
            if (!TestTrue(Case + TEXT(" begins with an opening cut"), Duel.StartCut(EFFLightCut::Opening)))
            {
                return false;
            }
            Duel.AdvanceAtRate(LightDuration + IdleMs * .001, Rate);
            TestTrue(Case + TEXT(" leaves the player idle with no contact"),
                Duel.Player->IsIdle() && Duel.Contacts.IsEmpty());
            const EFFLightCut Expected = IdleMs <= 300 ? EFFLightCut::Reverse : EFFLightCut::Opening;
            TestTrue(Case + TEXT(" starts the expected next cut"), Duel.StartCut(Expected));
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordChainResetTest, "FracturedFrontier.Combat.SwordChain.Reset",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordChainResetTest::RunTest(const FString& Parameters)
{
    FFFSwordChainDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    auto PrimeChain = [&]()
    {
        Duel.Reset(OutOfReach);
        const bool bStarted = Duel.StartCut(EFFLightCut::Opening);
        Duel.Advance(.641f);
        return bStarted && Duel.Player->IsIdle();
    };
    TestTrue(TEXT("Prime the chain for guard"), PrimeChain());
    TestTrue(TEXT("Start guard while the chain is open"), Duel.Player->StartGuard());
    Duel.Player->StopGuard();
    TestTrue(TEXT("Guard resets the next light to opening"), Duel.StartCut(EFFLightCut::Opening));

    TestTrue(TEXT("Prime the chain for dodge"), PrimeChain());
    TestTrue(TEXT("Start dodge while the chain is open"), Duel.Player->TryDodge(-FVector::ForwardVector));
    Duel.Advance(.601f);
    TestTrue(TEXT("Dodge resets the next light to opening"), Duel.StartCut(EFFLightCut::Opening));

    TestTrue(TEXT("Prime the chain for heavy"), PrimeChain());
    TestTrue(TEXT("Heavy starts independently of the open chain"), Duel.Player->TryAttack(true)
        && Duel.Player->IsHeavyAttack() && Duel.Player->GetLightCut() == EFFLightCut::None);
    Duel.Advance(1.141f);
    TestTrue(TEXT("Heavy resets the next light to opening"), Duel.StartCut(EFFLightCut::Opening));

    TestTrue(TEXT("Prime the chain for interruption"), PrimeChain());
    TestTrue(TEXT("Reverse becomes committed before interruption"), Duel.StartCut(EFFLightCut::Reverse));
    Duel.Player->Interrupt(.1f);
    Duel.Warden->GetOwner()->SetActorLocation(ContactLocation);
    Duel.Advance(.19f);
    TestTrue(TEXT("Interrupted cut ends without contact"), Duel.Player->IsIdle() && Duel.Contacts.IsEmpty());
    TestTrue(TEXT("Interruption resets the next light to opening"), Duel.StartCut(EFFLightCut::Opening));

    Duel.Reset(OutOfReach);
    for (int32 Swing = 0; Swing < 2; ++Swing)
    {
        TestTrue(TEXT("Warden light does not enter the player chain"), Duel.Warden->TryAttack(false)
            && Duel.Warden->GetLightCut() == EFFLightCut::None);
        Duel.Advance(1.461f);
    }
    return true;
}

#endif
