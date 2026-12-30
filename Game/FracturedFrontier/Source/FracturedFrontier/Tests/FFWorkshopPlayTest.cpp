#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelArena.h"
#include "FracturedFrontierCharacter.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Persistence/FFWorkshopSaveGame.h"
#include "Workshop/FFWorkshop.h"
#include "Workshop/FFWorkshopSite.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Player/FFPlayerState.h"
#include "Tests/AutomationCommon.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFWorkshopPlayTest, "FracturedFrontier.Workshop.PlayableWorkshop",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFWorkshopPlayTest::RunTest(const FString& Parameters)
{
    const FString Map = TEXT("/Game/FracturedFrontier/Tests/L_FFCraftingTest");
    if (!AutomationOpenMap(Map, true))
    {
        AddError(TEXT("Could not open the workshop"));
        return false;
    }

    struct FRun
    {
        FString Slot = TEXT("FF_Test_Workshop_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FGuid PlayerId;
        FFFInventory Saved;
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
                && Arena->Enemy.IsValid() && Arena->PlayerCombat && Arena->EnemyCombat && Arena->Workshop && Arena->Workshop->HUD && Arena->Workshop->Sites.Num() == 8)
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
                AddError(TEXT("Workshop timed out waiting for ") + Description);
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

    auto Approach = [this, Wait](int32 SiteId)
    {
        // Move to a fixed approach, then use normal camera aiming, range checks and key bindings.
        Wait(TEXT("approach site ") + FString::FromInt(SiteId), [SiteId](AFFDuelArena& A)
        {
            auto* Site = A.Workshop->Sites[SiteId].Get();
            if (!IsValid(Site)) { return false; }
            const FVector Location = Site->GetActorLocation() + FVector(-225, -86, 96);
            A.Player->SetActorLocationAndRotation(Location, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
            A.PC->SetControlRotation(FRotator(-15.f, 0.f, 0.f));
            return true;
        });
        AddCommand(new FWaitLatentCommand(.12f));
        Wait(TEXT("aim at site ") + FString::FromInt(SiteId), [SiteId](AFFDuelArena& A)
        {
            AActor* Target = nullptr;
            return A.Workshop->Character->FindInteractionTarget(Target) == EFFInteractionResult::Success
                && Target == A.Workshop->Sites[SiteId].Get();
        });
    };

    Wait(TEXT("fresh workshop"), [Run](AFFDuelArena& A)
    {
        Run->PlayerId = A.State->GetPersistentPlayerId();
        return A.State->GetInventory().GetRevision() == 0 && A.Round == EFFDuelState::Ready;
    });
    Approach(6);
    Press(EKeys::E);
    Wait(TEXT("locked chest"), [this](AFFDuelArena& A)
    {
        TestFalse(TEXT("No loot before the first win"), A.State->GetInventory().IsClaimed(6));
        return true;
    });

    for (int32 Id : {0, 2, 4})
    {
        Approach(Id);
        Press(EKeys::E);
        Wait(TEXT("resource grant ") + FString::FromInt(Id), [Id](AFFDuelArena& A)
        {
            return A.State->GetInventory().IsClaimed(Id);
        });
    }
    Press(EKeys::E);
    Press(EKeys::I);
    Press(EKeys::One);
    Wait(TEXT("no remote crafting"), [this](AFFDuelArena& A)
    {
        TestTrue(TEXT("Pack opens independently"), A.Workshop->bPackOpen && !A.Workshop->bAtForge);
        TestEqual(TEXT("No duplicate collection or remote recipe"), A.State->GetInventory().GetRevision(), 3);
        return true;
    });
    Press(EKeys::I);
    Approach(7);
    Press(EKeys::E);
    Wait(TEXT("open forge"), [](AFFDuelArena& A) { return A.Workshop->bAtForge; });
    Press(EKeys::R);
    Press(EKeys::One);
    Wait(TEXT("stash does not silently supply recipes"), [this](AFFDuelArena& A)
    {
        const auto& Items = A.State->GetInventory();
        TestEqual(TEXT("One ore stored"), Items.GetCount(EFFItem::Ore, true), 1);
        TestEqual(TEXT("Insufficient ore leaves timber untouched"), Items.GetCount(EFFItem::Timber), 2);
        return true;
    });
    Press(EKeys::V);
    Approach(0);
    Press(EKeys::One);
    Wait(TEXT("leaving the forge closes it"), [this](AFFDuelArena& A)
    {
        TestFalse(TEXT("Cannot keep using a distant forge"), A.Workshop->bAtForge);
        TestEqual(TEXT("No distant crafting cost"), A.State->GetInventory().GetCount(EFFItem::Ore), 2);
        return true;
    });
    Approach(7);
    Press(EKeys::E);
    Press(EKeys::One);
    Press(EKeys::G);
    Press(EKeys::B);
    Press(EKeys::Three);
    Press(EKeys::T);
    Wait(TEXT("gear and preparation benefits"), [this](AFFDuelArena& A)
    {
        const auto& Progress = A.State->GetProgression();
        const auto& Items = A.State->GetInventory();
        TestEqual(TEXT("First craft earns one point only"), Progress.GetEarnedPoints(), 1);
        TestTrue(TEXT("Smithing paid from shared pool"), Progress.IsSmithingUnlocked() && Progress.GetAvailablePoints() == 0);
        TestEqual(TEXT("Crafting proficiency"), Items.GetProficiency(), 2);
        TestTrue(TEXT("Iron sword equipped"), Items.IsEquipped());
        TestEqual(TEXT("Tonic adds 30 stamina"), A.PlayerCombat->GetMaxStamina(), 130.f);
        return true;
    });
    Press(EKeys::F);
    Wait(TEXT("challenge"), [](AFFDuelArena& A) { return A.Round == EFFDuelState::Fighting && !A.Workshop->bPackOpen; });
    Press(EKeys::G);
    Wait(TEXT("first enemy attack"), [](AFFDuelArena& A) { return A.EnemyCombat->GetPhase() == EFFCombatPhase::Windup; });
    for (int32 Hit = 1; Hit <= 2; ++Hit)
    {
        Press(EKeys::MiddleMouseButton);
        Wait(TEXT("equipped strike"), [this, Hit](AFFDuelArena& A)
        {
            if (!A.PlayerCombat->IsIdle() || A.State->GetProgression().GetSwordProficiency() != Hit * 2) { return false; }
            TestEqual(TEXT("Heavy hit gains five damage"), A.EnemyCombat->GetHealth(), 100.f - 49.f * Hit);
            TestEqual(TEXT("One wear per damaging strike"), A.State->GetInventory().GetDurability(), 20 - Hit);
            return true;
        });
    }
    Press(EKeys::LeftMouseButton);
    Wait(TEXT("first win"), [](AFFDuelArena& A)
    {
        return A.Round == EFFDuelState::Won && A.bShowSkills && A.PlayerCombat->IsIdle();
    });
    Press(EKeys::P);
    Approach(6);
    Press(EKeys::E);
    Press(EKeys::E);
    Wait(TEXT("one ember"), [this](AFFDuelArena& A)
    {
        TestEqual(TEXT("One chest grant"), A.State->GetInventory().GetCount(EFFItem::Ember), 1);
        TestEqual(TEXT("Victory adds two points"), A.State->GetProgression().GetAvailablePoints(), 2);
        return true;
    });
    Approach(7);
    Press(EKeys::E);
    Press(EKeys::Two);
    Wait(TEXT("tempered weapon"), [Run](AFFDuelArena& A)
    {
        Run->Saved = A.State->GetInventory();
        return Run->Saved.GetQuality() == 2 && Run->Saved.GetDamageBonus() == 10.f && Run->Saved.GetDurability() == 40;
    });
    Press(EKeys::K);
    Press(EKeys::J);
    Wait(TEXT("two verified save destinations"), [Run, Map](AFFDuelArena& A)
    {
        if (!UFFWorkshopSaveGame::Exists(false, Run->Slot) || !UFFWorkshopSaveGame::Exists(true, Run->Slot)) { return false; }
        UGameplayStatics::OpenLevel(&A, FName(*Map));
        return true;
    });
    Wait(TEXT("new session"), [Run](AFFDuelArena& A) { return A.State->GetPersistentPlayerId() != Run->PlayerId; });
    Press(EKeys::L);
    Wait(TEXT("reload after travel"), [Run](AFFDuelArena& A)
    {
        return A.State->GetPersistentPlayerId() == Run->PlayerId && A.State->GetInventory() == Run->Saved
            && A.State->GetProgression().IsSmithingUnlocked() && A.PlayerCombat->GetMaxStamina() == 130.f;
    });
    Press(EKeys::G);
    Press(EKeys::O);
    Wait(TEXT("recovery and expiry"), [this, Run](AFFDuelArena& A)
    {
        TestTrue(TEXT("Separate copy restores inventory"), A.State->GetInventory() == Run->Saved);
        A.Workshop->Update(61.f);
        TestEqual(TEXT("Preparation benefit expires"), A.PlayerCombat->GetMaxStamina(), 100.f);
        TestEqual(TEXT("No permanent tonic"), A.Workshop->GetStaminaBonus(), 0.f);
        return true;
    });
    AddCommand(new FFunctionLatentCommand([Run]()
    {
        const FString Root = FPaths::ProjectSavedDir() / TEXT("SaveGames") / Run->Slot;
        for (const TCHAR* Suffix : {TEXT("_A.sav"), TEXT("_B.sav"), TEXT("_Recovery_A.sav"), TEXT("_Recovery_B.sav")})
        {
            IFileManager::Get().Delete(*(Root + Suffix));
        }
        return true;
    }));
    return true;
}

#endif
