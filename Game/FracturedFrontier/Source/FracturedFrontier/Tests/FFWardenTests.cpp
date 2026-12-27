#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

namespace
{
    struct FFFWardenDuel
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UFFCombatComponent* Player = nullptr;
        UFFCombatComponent* Warden = nullptr;

        ~FFFWardenDuel()
        {
            if (World)
            {
                World->DestroyWorld(false);
            }
        }

        bool Initialize(FAutomationTestBase& Test)
        {
            if (!Test.TestNotNull(TEXT("Isolated world"), World)) { return false; }
            auto* Hero = World->SpawnActor<ACharacter>();
            auto* Rival = World->SpawnActor<ACharacter>(FVector(145., 0., 0.), FRotator(0., 180., 0.));
            if (!Test.TestNotNull(TEXT("Player pawn"), Hero) || !Test.TestNotNull(TEXT("Warden pawn"), Rival))
            {
                return false;
            }
            Player = NewObject<UFFCombatComponent>(Hero);
            Player->RegisterComponent();
            Warden = NewObject<UFFCombatComponent>(Rival);
            Warden->ConfigureWarden();
            Warden->RegisterComponent();
            return true;
        }

        void AdvanceFrame(float Seconds)
        {
            World->TimeSeconds += Seconds;
            Player->TickComponent(Seconds, LEVELTICK_All, &Player->PrimaryComponentTick);
            Warden->TickComponent(Seconds, LEVELTICK_All, &Warden->PrimaryComponentTick);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWardenLightPressureTest, "FracturedFrontier.Combat.Warden.LightPressure",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFWardenLightPressureTest::RunTest(const FString& Parameters)
{
    FFFWardenDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    const float InitialWardenHealth = Duel.Warden->GetHealth();
    TestTrue(TEXT("First light attack starts"), Duel.Player->TryAttack());
    Duel.AdvanceFrame(.32f);
    const float WardenHealthAfterFirstHit = Duel.Warden->GetHealth();
    TestTrue(TEXT("First light attack damages the idle Warden"), WardenHealthAfterFirstHit < InitialWardenHealth);
    TestTrue(TEXT("Warden can start a heavy attack after taking the first hit"), Duel.Warden->TryAttack(true));

    Duel.AdvanceFrame(.34f);
    TestTrue(TEXT("Second light attack starts after the first recovers"), Duel.Player->TryAttack());
    Duel.AdvanceFrame(.32f);
    TestTrue(TEXT("Second light attack damages the Warden again"), Duel.Warden->GetHealth() < WardenHealthAfterFirstHit);
    TestTrue(TEXT("Warden stays in its heavy windup through the second hit"),
        Duel.Warden->GetPhase() == EFFCombatPhase::Windup && Duel.Warden->IsHeavyAttack());

    const float PlayerHealthBeforeRetaliation = Duel.Player->GetHealth();
    Duel.AdvanceFrame(.75f);
    TestTrue(TEXT("The Warden lands its committed heavy attack"), Duel.Player->GetHealth() < PlayerHealthBeforeRetaliation);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWardenHeavyInterruptTest, "FracturedFrontier.Combat.Warden.HeavyInterrupt",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFWardenHeavyInterruptTest::RunTest(const FString& Parameters)
{
    FFFWardenDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    const float InitialWardenHealth = Duel.Warden->GetHealth();
    const float InitialPlayerHealth = Duel.Player->GetHealth();
    TestTrue(TEXT("Warden starts a heavy attack"), Duel.Warden->TryAttack(true));
    Duel.AdvanceFrame(.20f);
    TestTrue(TEXT("Player starts a heavy attack during the Warden windup"), Duel.Player->TryAttack(true));
    Duel.AdvanceFrame(.46f);
    Duel.AdvanceFrame(.12f);
    TestTrue(TEXT("Player heavy attack damages the Warden"), Duel.Warden->GetHealth() < InitialWardenHealth);
    TestTrue(TEXT("Player heavy attack staggers the Warden"), Duel.Warden->GetPhase() == EFFCombatPhase::Stagger);
    Duel.AdvanceFrame(1.f);
    TestEqual(TEXT("The interrupted swing cannot hit the player later"), Duel.Player->GetHealth(), InitialPlayerHealth);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWardenParryOpeningTest, "FracturedFrontier.Combat.Warden.ParryOpening",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFWardenParryOpeningTest::RunTest(const FString& Parameters)
{
    FFFWardenDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    TArray<EFFCombatResult> Results;
    const auto ResultHandle = Duel.Player->OnCombatResult.AddLambda([&Results](auto*, auto*, EFFCombatResult Result)
    {
        Results.Add(Result);
    });
    TestTrue(TEXT("Warden starts a light attack"), Duel.Warden->TryAttack());
    Duel.AdvanceFrame(.69f);
    TestTrue(TEXT("Player guards just before the Warden's strike"), Duel.Player->StartGuard());
    Duel.AdvanceFrame(.12f);
    TestTrue(TEXT("The Warden's attack was parried"), Results.Num() == 1 && Results[0] == EFFCombatResult::Parried);
    Duel.Player->OnCombatResult.Remove(ResultHandle);
    TestTrue(TEXT("Parry staggers the Warden"), Duel.Warden->GetPhase() == EFFCombatPhase::Stagger);

    Duel.Player->StopGuard();
    const float WardenHealthBeforeRiposte = Duel.Warden->GetHealth();
    TestTrue(TEXT("Player starts a light attack during the opening"), Duel.Player->TryAttack());
    Duel.AdvanceFrame(.32f);
    TestTrue(TEXT("Light attack during the opening damages the Warden"), Duel.Warden->GetHealth() < WardenHealthBeforeRiposte);
    Duel.AdvanceFrame(.77f);
    TestTrue(TEXT("The parry opening is still active at 1.09 seconds"), Duel.Warden->GetPhase() == EFFCombatPhase::Stagger);
    Duel.AdvanceFrame(.02f);
    TestTrue(TEXT("The parry opening has ended at 1.11 seconds"), Duel.Warden->IsIdle());
    return true;
}

#endif
