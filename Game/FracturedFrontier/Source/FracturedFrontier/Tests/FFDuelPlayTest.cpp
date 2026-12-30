#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelArena.h"
#include "Combat/FFDuelHUD.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/SpringArmComponent.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Player/FFPlayerState.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFDuelPlayTest, "FracturedFrontier.Combat.PlayableDuel",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFDuelPlayTest::RunTest(const FString& Parameters)
{
    const FString Map = TEXT("/Game/FracturedFrontier/Tests/L_FFCombatTest");
    if (!AutomationOpenMap(Map, true))
    {
        AddError(TEXT("Could not open the duel arena"));
        return false;
    }

    struct FRun
    {
        FString Slot = TEXT("FF_Test_Duel_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FGuid PlayerId;
        int32 Sword = 0;
        float StaminaBefore = 0.f;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();
    // Wait on gameplay state rather than assuming a particular render frame rate.
    using FCheck = TFunction<bool(AFFDuelArena&)>;
    auto Wait = [this, Run](const FString& Description, FCheck Check, double Limit = 5.)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, Check, Description, Limit, Start = -1.]() mutable
        {
            if (Run->bFailed)
            {
                return true;
            }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Arena = World ? Cast<AFFDuelArena>(
                UGameplayStatics::GetActorOfClass(World, AFFDuelArena::StaticClass())) : nullptr;
            if (Arena && Arena->PC.IsValid() && Arena->State.IsValid() && Arena->Player.IsValid()
                && Arena->Enemy.IsValid() && Arena->PlayerCombat && Arena->EnemyCombat && Arena->HUD)
            {
                Arena->Slot = Run->Slot;
                if (Check(*Arena))
                {
                    return true;
                }
            }
            if (Start < 0.)
            {
                Start = FPlatformTime::Seconds();
            }
            if (FPlatformTime::Seconds() - Start > Limit)
            {
                Run->bFailed = true;
                AddError(TEXT("Duel timed out waiting for ") + Description);
            }
            return Run->bFailed;
        }));
    };
    auto Key = [this, Wait](FKey Button, EInputEvent Event)
    {
        Wait(Button.ToString(), [Button, Event](AFFDuelArena& Arena)
        {
            Arena.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Event, Event == IE_Pressed ? 1.f : 0.f));
            return true;
        });
        AddCommand(new FWaitLatentCommand(.04f));
    };
    auto Press = [Key](FKey Button)
    {
        Key(Button, IE_Pressed);
        Key(Button, IE_Released);
    };

    Wait(TEXT("clean start"), [Run](AFFDuelArena& A)
    {
        Run->PlayerId = A.State->GetPersistentPlayerId();
        return A.Round == EFFDuelState::Ready && A.State->GetProgression().GetExperience() == 0;
    });
    Press(EKeys::E);
    Wait(TEXT("challenge input"), [](auto& A) { return A.Round == EFFDuelState::Fighting; });
    Press(EKeys::K);
    Wait(TEXT("first enemy windup"), [this, Run](auto& A)
    {
        if (A.EnemyCombat->GetPhase() != EFFCombatPhase::Windup)
        {
            return false;
        }
        TestFalse(TEXT("No mid-fight save"), UGameplayStatics::DoesSaveGameExist(Run->Slot, 0));
        return true;
    });
    for (int32 Hit = 1; Hit <= 2; ++Hit)
    {
        Press(EKeys::MiddleMouseButton);
        Wait(TEXT("heavy hit followed by recovery"), [Hit](auto& A)
        {
            return A.PlayerCombat->IsIdle() && A.State->GetProgression().GetSwordProficiency() == Hit * 2;
        });
    }
    Press(EKeys::LeftMouseButton);
    Wait(TEXT("victory and specialties"), [Run](auto& A)
    {
        Run->Sword = A.State->GetProgression().GetSwordProficiency();
        return A.Round == EFFDuelState::Won && A.bShowSkills && A.PlayerCombat->IsIdle();
    });
    Press(EKeys::Two);
    Wait(TEXT("locked prerequisite"), [this](AFFDuelArena& A)
    {
        TestEqual(TEXT("No points wasted"), A.State->GetProgression().GetAvailablePoints(), 2);
        const USpringArmComponent* Boom = A.Player->FindComponentByClass<USpringArmComponent>();
        TestTrue(TEXT("Defeated opponent leaves the camera clear"), Boom && !Boom->IsCollisionFixApplied());
        return true;
    });
    Press(EKeys::One);
    Press(EKeys::Three);
    Key(EKeys::P, IE_Pressed);
    Wait(TEXT("duplicate skill menu release"), [](AFFDuelArena& A)
    {
        const auto Release = FInputKeyEventArgs::CreateSimulated(EKeys::P, IE_Released, 0.f);
        A.PC->InputKey(Release);
        A.PC->InputKey(Release);
        return true;
    });
    Wait(TEXT("one menu toggle"), [](auto& A) { return !A.bShowSkills; });
    Press(EKeys::K);
    Wait(TEXT("safe duel save"), [Map, Run](auto& A)
    {
        if (!UGameplayStatics::DoesSaveGameExist(Run->Slot, 0))
        {
            return false;
        }
        UGameplayStatics::OpenLevel(&A, FName(*Map));
        return true;
    });
    AddCommand(new FWaitForMapToLoadCommand());
    Wait(TEXT("new player"), [Run](auto& A) { return A.State->GetPersistentPlayerId() != Run->PlayerId; });
    Press(EKeys::L);
    Wait(TEXT("restored duel"), [Run](auto& A)
    {
        const auto& Progress = A.State->GetProgression();
        return A.State->GetPersistentPlayerId() == Run->PlayerId && Progress.GetSpentPoints() == 2
            && Progress.GetSwordProficiency() == Run->Sword && A.PlayerCombat->GetMaxStamina() == 110.f;
    });
    Wait(TEXT("stand on the arena floor"), [](auto& A)
    {
        return A.Player->GetCharacterMovement()->IsMovingOnGround();
    });
    Key(EKeys::SpaceBar, IE_Pressed);
    Wait(TEXT("Space alone jumps in the duel arena"), [this](auto& A)
    {
        if (!A.Player->GetCharacterMovement()->IsFalling()) { return false; }
        TestTrue(TEXT("Jumping leaves duel combat idle"), A.PlayerCombat->IsIdle());
        TestEqual(TEXT("Jumping spends no stamina"), A.PlayerCombat->GetStamina(), A.PlayerCombat->GetMaxStamina());
        return true;
    });
    Key(EKeys::SpaceBar, IE_Released);
    Wait(TEXT("land before challenging the restored opponent"), [](auto& A)
    {
        return A.Player->GetCharacterMovement()->IsMovingOnGround();
    });
    Press(EKeys::E);
    Key(EKeys::RightMouseButton, IE_Pressed);
    Wait(TEXT("successful block"), [](auto& A) { return A.State->GetProgression().GetDefenseProficiency() > 0; });
    Key(EKeys::RightMouseButton, IE_Released);
    Wait(TEXT("record stamina after the block"), [Run](auto& A)
    {
        if (!A.PlayerCombat->IsIdle()) { return false; }
        Run->StaminaBefore = A.PlayerCombat->GetStamina();
        return true;
    });
    Press(EKeys::C);
    Wait(TEXT("verify C alone is harmless during the duel"), [this, Run](auto& A)
    {
        TestTrue(TEXT("C leaves duel combat idle"), A.PlayerCombat->IsIdle());
        TestTrue(TEXT("C spends no stamina in the duel"), A.PlayerCombat->GetStamina() >= Run->StaminaBefore);
        Run->StaminaBefore = A.PlayerCombat->GetStamina();
        return true;
    });
    Key(EKeys::RightMouseButton, IE_Pressed);
    Wait(TEXT("guard before the duel roll"), [this, Run](auto& A)
    {
        if (!A.PlayerCombat->IsGuarding()) { return false; }
        TestEqual(TEXT("Duel guard spends five stamina"), A.PlayerCombat->GetStamina(), Run->StaminaBefore - 5.f);
        return true;
    });
    Press(EKeys::SpaceBar);
    Wait(TEXT("RMB and Space start the duel roll"), [this, Run](auto& A)
    {
        if (!A.PlayerCombat->IsDodging()) { return false; }
        TestEqual(TEXT("The duel roll credits guard toward the 28 stamina cost"),
            A.PlayerCombat->GetStamina(), Run->StaminaBefore - 28.f);
        TestTrue(TEXT("The duel roll keeps the pawn grounded"), A.Player->GetCharacterMovement()->IsMovingOnGround());
        return true;
    });
    Wait(TEXT("finish the duel roll with RMB still held"), [this, Run](auto& A)
    {
        if (A.PlayerCombat->IsRollCommitted()) { return false; }
        TestTrue(TEXT("Held RMB restores duel guard"), A.PlayerCombat->IsGuarding());
        TestFalse(TEXT("Restored duel guard cannot parry"), A.PlayerCombat->IsParrying());
        TestTrue(TEXT("Restoring duel guard spends no additional stamina"),
            A.PlayerCombat->GetStamina() >= Run->StaminaBefore - 28.f);
        return true;
    });
    Key(EKeys::RightMouseButton, IE_Released);
    Wait(TEXT("release restored duel guard"), [this](auto& A)
    {
        TestFalse(TEXT("Releasing RMB drops restored duel guard"), A.PlayerCombat->IsGuarding());
        return true;
    });
    Wait(TEXT("defeat"), [](auto& A) { return A.Round == EFFDuelState::Lost; }, 24.);
    Press(EKeys::E);
    Wait(TEXT("respawn with progress"), [Run](auto& A)
    {
        return A.Round == EFFDuelState::Ready && A.PlayerCombat->IsAlive()
            && !A.Player->GetMesh()->IsSimulatingPhysics()
            && A.Player->GetMesh()->GetAttachParent() == A.Player->GetRootComponent()
            && A.State->GetPersistentPlayerId() == Run->PlayerId && A.State->GetProgression().GetSpentPoints() == 2
            && A.State->GetProgression().GetDefenseProficiency() > 0;
    });
    Key(EKeys::W, IE_Pressed);
    Wait(TEXT("movement after respawn"), [](auto& A)
    {
        const double StartX = A.Home.GetLocation().X;
        return A.Player->GetActorLocation().X > StartX + 30.
            && A.Player->GetMesh()->GetComponentLocation().X > StartX + 30.;
    });
    Key(EKeys::W, IE_Released);
    AddCommand(new FFunctionLatentCommand([Run]()
    {
        if (UGameplayStatics::DoesSaveGameExist(Run->Slot, 0))
        {
            UGameplayStatics::DeleteGameInSlot(Run->Slot, 0);
        }
        return true;
    }));
    return true;
}

#endif
