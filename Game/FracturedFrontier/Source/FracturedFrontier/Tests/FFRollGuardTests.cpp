#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRollGuardContactTest, "FracturedFrontier.Combat.RollGuard.ContactTiming",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRollGuardContactTest::RunTest(const FString& Parameters)
{
    TArray<EFFCombatResult> Contacts;
    auto* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Isolated world"), World)) { return false; }
    ON_SCOPE_EXIT { World->DestroyWorld(false); };

    // At the origin the player overlaps the first active blade pose and faces the incoming sword.
    const FVector EnemyLocation = FVector::ForwardVector.RotateAngleAxis(60., FVector::UpVector) * 110.;
    auto* Hero = World->SpawnActor<ACharacter>();
    auto* Rival = World->SpawnActor<ACharacter>(EnemyLocation, FRotator(0., 180., 0.));
    if (!TestNotNull(TEXT("Player"), Hero) || !TestNotNull(TEXT("Opponent"), Rival)) { return false; }
    auto* Player = NewObject<UFFCombatComponent>(Hero);
    Player->RegisterComponent();
    auto* Enemy = NewObject<UFFCombatComponent>(Rival);
    Enemy->ConfigureEnemy();
    Enemy->RegisterComponent();

    Player->OnSwordContact.AddLambda([&Contacts](EFFCombatResult Result, const FFFSwordContact&)
    {
        Contacts.Add(Result);
    });
    const auto Advance = [](UFFCombatComponent& Combat, float Seconds)
    {
        Combat.TickComponent(Seconds, LEVELTICK_All, &Combat.PrimaryComponentTick);
    };

    struct FCase
    {
        FString Name;
        float WindupRemaining;
        bool bRelease;
        EFFCombatResult Expected;
    };
    const FCase Cases[] = {
        {TEXT("Contact 1 ms before recovery ends"), .099f, false, EFFCombatResult::Hit},
        {TEXT("Contact 1 ms after recovery ends"), .101f, false, EFFCombatResult::Blocked},
        {TEXT("Contact after releasing guard during recovery"), .101f, true, EFFCombatResult::Hit},
    };
    for (const FCase& Case : Cases)
    {
        Player->ResetCombat();
        Enemy->ResetCombat();
        Contacts.Reset();
        if (!TestTrue(Case.Name + TEXT(" starts a roll and sword attack"),
            Player->TryDodge(-FVector::ForwardVector) && Enemy->TryAttack()))
        {
            return false;
        }
        Advance(*Player, .50f);
        Hero->SetActorLocation(FVector::ZeroVector);
        Advance(*Enemy, .70f - Case.WindupRemaining);
        TestTrue(Case.Name + TEXT(" begins the frame with 100 ms of roll recovery left"),
            FMath::IsNearlyEqual(Player->GetRecoveryRemaining(), .10f, .000001f));
        Player->SetRollGuardHeld(true);
        if (Case.bRelease) { Player->StopGuard(); }

        // The defender's tick crosses the recovery boundary before the enemy's tick resolves contact.
        World->TimeSeconds += .20f;
        Advance(*Player, .20f);
        TestEqual(Case.Name + TEXT(" raises guard only while held"), Player->IsGuarding(), !Case.bRelease);
        TestFalse(Case.Name + TEXT(" opens no parry window"), Player->IsParrying());
        Advance(*Enemy, .20f);
        TestTrue(Case.Name + TEXT(" produces the expected sword contact"),
            Contacts.Num() == 1 && Contacts[0] == Case.Expected);
        if (Case.Expected == EFFCombatResult::Blocked)
        {
            TestEqual(Case.Name + TEXT(" preserves health"), Player->GetHealth(), Player->GetMaxHealth());
            TestEqual(Case.Name + TEXT(" spends only 28 for the roll and 22 for the block"),
                Player->GetStamina(), Player->GetMaxStamina() - 50.f);
        }
    }
    return true;
}

#endif
