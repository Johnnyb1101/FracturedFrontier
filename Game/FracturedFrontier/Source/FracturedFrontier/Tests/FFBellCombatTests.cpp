#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"
#include "Region/FFBellCourt.h"

namespace
{
    struct FFFBellDuel
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UFFCombatComponent* Player = nullptr;
        UFFCombatComponent* Boss = nullptr;

        ~FFFBellDuel()
        {
            if (World) { World->DestroyWorld(false); }
        }

        bool Initialize(FAutomationTestBase& Test)
        {
            if (!Test.TestNotNull(TEXT("Isolated world"), World)) { return false; }
            auto* Hero = World->SpawnActor<ACharacter>();
            auto* Enemy = World->SpawnActor<ACharacter>(FVector(145., 0., 0.), FRotator(0., 180., 0.));
            if (!Test.TestNotNull(TEXT("Hero"), Hero) || !Test.TestNotNull(TEXT("Bellbreaker"), Enemy)) { return false; }
            Player = NewObject<UFFCombatComponent>(Hero);
            Player->RegisterComponent();
            Boss = NewObject<UFFCombatComponent>(Enemy);
            Boss->ConfigureBellbreaker();
            Boss->RegisterComponent();
            return true;
        }

        static void Tick(UFFCombatComponent* Combat, float Seconds)
        {
            Combat->TickComponent(Seconds, LEVELTICK_All, &Combat->PrimaryComponentTick);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFBellFractureTest, "FracturedFrontier.Combat.Bellbreaker.Fracture",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFBellFractureTest::RunTest(const FString& Parameters)
{
    FFFBellDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }
    auto* Player = Duel.Player;
    auto* Boss = Duel.Boss;
    int32 Deaths = 0;
    Boss->OnDeath.AddLambda([&Deaths, Player](auto* Source) { Deaths += Source == Player; });
    for (float Bonus : {0.f, 10.f, 300.f})
    {
        Boss->ResetCombat();
        Player->SetBonuses(Bonus, 10.f, 15.f, 1.1f);
        Player->ResetCombat(112.f);
        Deaths = 0;
        TestEqual(TEXT("New attempt starts at full health"), Boss->GetHealth(), 200.f);
        TestFalse(TEXT("A retry clears phase two"), Boss->IsSecondPhase());
        // Three ordinary hits (44 + 44 + 24), two tempered heavies or one lethal test hit.
        const int32 Swings = Bonus == 0.f ? 3 : Bonus == 10.f ? 2 : 1;
        auto Attack = [&]()
        {
            for (int32 Index = 0; Index < Swings; ++Index)
            {
                TestTrue(TEXT("Sword ready"), Player->TryAttack(Index < 2));
                Duel.Tick(Player, 1.2f);
            }
        };
        TestTrue(TEXT("Boss starts a committed blow"), Boss->TryAttack(true));
        Attack();
        const float Stamina = Player->GetStamina();
        Duel.Tick(Boss, 20.f);
        Duel.Tick(Player, 20.f);
        TestTrue(TEXT("Both clocks stop during the fracture"), Boss->GetPhase() == EFFCombatPhase::Paused
            && Player->GetPhase() == EFFCombatPhase::Paused);
        TestEqual(TEXT("No hit bypasses the transition"), Boss->GetHealth(), 100.f);
        TestEqual(TEXT("The interrupted blow never lands"), Player->GetHealth(), 112.f);
        TestEqual(TEXT("No stamina changes during the shot"), Player->GetStamina(), Stamina);
        TestFalse(TEXT("No action can skip the scene"), Player->TryAttack() || Player->StartGuard()
            || Player->TryDodge(FVector::ZeroVector) || Boss->TryAttack());
        TestEqual(TEXT("Transition does not count as a kill"), Deaths, 0);
        Player->ResumeAfterFracture();
        Boss->ResumeAfterFracture();
        TestTrue(TEXT("Actions resume in phase two"), Player->IsIdle() && Boss->IsIdle() && Boss->IsSecondPhase());
        TestEqual(TEXT("Preparation persists across the pause"), Player->GetMaxStamina(), 110.f);
        Duel.Tick(Boss, 30.f);
        Duel.Tick(Player, 5.f);
        TestEqual(TEXT("The boss cannot heal back through half"), Boss->GetHealth(), 100.f);
        Attack();
        TestFalse(TEXT("The second phase can be defeated"), Boss->IsAlive());
        TestEqual(TEXT("One victory event"), Deaths, 1);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFBellOpeningTest, "FracturedFrontier.Combat.Bellbreaker.Overhead",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFBellOpeningTest::RunTest(const FString& Parameters)
{
    FFFBellDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }
    auto* Player = Duel.Player;
    auto* Boss = Duel.Boss;
    TestTrue(TEXT("Overhead starts"), Boss->TryAttack(true));
    TestTrue(TEXT("Player lands a light strike"), Player->TryAttack());
    Duel.Tick(Player, .7f);
    Duel.Tick(Boss, 1.30f);
    TestEqual(TEXT("Hit during windup deals damage"), Boss->GetHealth(), 176.f);
    TestTrue(TEXT("The committed windup lasts over a second"), Boss->GetPhase() == EFFCombatPhase::Windup);
    FVector Base, Tip;
    Boss->GetBladeEndpoints(Base, Tip);
    TestTrue(TEXT("Sword raised overhead"), Tip.Z > Base.Z + 80.);
    Player->GetOwner()->SetActorLocation(FVector(0., 100., 0.));
    Duel.Tick(Boss, .35f);
    TestEqual(TEXT("Sidestep clears the locked vertical arc"), Player->GetHealth(), 100.f);
    Player->GetOwner()->SetActorLocation(FVector::ZeroVector);
    TestTrue(TEXT("Time to start a heavy counter"), Player->TryAttack(true));
    Duel.Tick(Player, 1.2f);
    Duel.Tick(Boss, 1.2f);
    TestEqual(TEXT("Starter sword counter connects"), Boss->GetHealth(), 132.f);
    TestTrue(TEXT("Boss still recovering when player regains control"), Player->IsIdle()
        && Boss->GetPhase() == EFFCombatPhase::Recovery);
    Duel.Tick(Boss, .5f);
    TestTrue(TEXT("Boss can attack again"), Boss->TryAttack(true));
    Duel.Tick(Boss, 1.7f);
    TestEqual(TEXT("Standing in the path takes a single heavy hit"), Player->GetHealth(), 69.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFBellShockTest, "FracturedFrontier.Combat.Bellbreaker.Shock",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFBellShockTest::RunTest(const FString& Parameters)
{
    using namespace FFBellCourt;
    const FVector Center(CenterX, CenterY, 0.);
    TestFalse(TEXT("Court corner remains playable"), Outside(Center + FVector(1030., -1030., 0.)));
    TestTrue(TEXT("Retreat across an edge"), Outside(Center + FVector(0., 1031., 0.)));
    FShock Shock;
    TestTrue(TEXT("First and third lanes marked"), Shock.Marks(FVector(2450., CenterY, 0.)) && Shock.Marks(Center));
    TestFalse(TEXT("Second lane and rim are safe"), Shock.Marks(FVector(2950., CenterY, 0.))
        || Shock.Marks(FVector(CenterX, CenterY + 1010., 0.)));
    TestTrue(TEXT("No early contact"), Shock.Advance(1.7f, Center) < 0.f && Shock.Progress() > .9f);
    TestTrue(TEXT("One impact at the end of the warning"),
        FMath::IsNearlyEqual(Shock.Advance(.2f, Center), .1f, .0001f));
    TestTrue(TEXT("No repeated hit on the same tiles"), Shock.Parity() == INDEX_NONE && Shock.Advance(.1f, Center) < 0.f);
    TestTrue(TEXT("A hitch starts a fresh warning"), Shock.Advance(12.f, Center) < 0.f
        && Shock.Parity() == 1 && Shock.Progress() == 0.f);
    TestTrue(TEXT("Second and fourth lanes marked"), Shock.Marks(FVector(2950., CenterY, 0.))
        && Shock.Marks(FVector(3950., CenterY, 0.)));
    TestTrue(TEXT("Previously marked lane is safe through impact"), Shock.Advance(1.9f, Center) < 0.f);

    FFFBellDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }
    auto* Player = Duel.Player;
    auto* Boss = Duel.Boss;
    Boss->ShockFloor(*Player, .1f);
    TestEqual(TEXT("No shocks in phase one"), Player->GetHealth(), 100.f);
    Boss->ResetCombat(100.f);
    TestFalse(TEXT("Setting health alone cannot skip the fracture"), Boss->IsSecondPhase());
    TestTrue(TEXT("Strike at the threshold"), Player->TryAttack());
    Duel.Tick(Player, .7f);
    Boss->ResumeAfterFracture();
    Player->ResumeAfterFracture();
    TestTrue(TEXT("Guard up"), Player->StartGuard());
    Boss->ShockFloor(*Player, .1f);
    TestEqual(TEXT("A perfect guard cannot block the floor"), Player->GetHealth(), 82.f);
    for (const float Age : {.039f, .04f, .279f, .28f})
    {
        Player->ResetCombat();
        TestTrue(TEXT("Roll starts"), Player->TryDodge(FVector::RightVector));
        Boss->ShockFloor(*Player, Age);
        TestEqual(TEXT("Shock uses the same roll window as swords"), Player->GetHealth(),
            Age >= .04f && Age < .28f ? 100.f : 82.f);
    }
    Player->ResetCombat(18.f);
    int32 Deaths = 0;
    Player->OnDeath.AddLambda([&Deaths, Boss](auto* Source) { Deaths += Source == Boss; });
    Boss->ShockFloor(*Player, .1f);
    Boss->ShockFloor(*Player, .1f);
    TestTrue(TEXT("One death attributed to the boss"), Deaths == 1 && !Player->IsAlive());
    return true;
}

#endif
