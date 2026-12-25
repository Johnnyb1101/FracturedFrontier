#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelArena.h"
#include "FracturedFrontierCharacter.h"
#include "HAL/FileManager.h"
#include "Components/BoxComponent.h"
#include "Homestead/FFCampPiece.h"
#include "Homestead/FFHomesteadDirector.h"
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFHomesteadPlayTest, "FracturedFrontier.Homestead.PlayableHomestead",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFHomesteadPlayTest::RunTest(const FString& Parameters)
{
    const FString Map = TEXT("/Game/FracturedFrontier/Tests/L_FFHomesteadTest");
    if (!AutomationOpenMap(Map, true))
    {
        AddError(TEXT("Could not open the homestead"));
        return false;
    }

    struct FRun
    {
        FString Slot = TEXT("FF_Test_Homestead_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        FGuid PlayerId;
        FGuid Drop;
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
                && Arena->Enemy.IsValid() && Arena->PlayerCombat && Arena->EnemyCombat && Arena->Workshop && Arena->Workshop->HUD
                && Arena->Homestead && Arena->Homestead->HUD && Arena->Homestead->Home.Owner.IsValid())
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
                AddError(TEXT("Homestead timed out waiting for ") + Description);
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

    auto Move = [this, Wait](const FVector& Point)
    {
        Wait(TEXT("walkable approach"), [Point](AFFDuelArena& A)
        {
            A.Player->SetActorLocationAndRotation(Point, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
            A.PC->SetControlRotation(FRotator(-15, 0, 0));
            return true;
        });
        AddCommand(new FWaitLatentCommand(.15f));
    };
    auto Interact = [Move, Press](FVector Point)
    {
        Move(Point + FVector(-225, -86, 100));
        Press(EKeys::E);
    };
    auto Defeat = [Wait, Move, Press](int32 ExpectedLife)
    {
        Move(FVector(-254, 0, 100));
        Wait(TEXT("low-health challenge"), [](AFFDuelArena& A)
        {
            A.PlayerCombat->ResetCombat(1.f);
            return true;
        });
        Press(EKeys::F);
        Wait(TEXT("start encounter"), [](AFFDuelArena& A) { return A.Round == EFFDuelState::Fighting; });
        Wait(TEXT("death and automatic safe respawn"), [ExpectedLife](AFFDuelArena& A)
        {
            return A.Round == EFFDuelState::Ready && A.PlayerCombat->IsAlive() && A.Homestead->Home.Life == ExpectedLife;
        }, 10.);
    };

    Wait(TEXT("new session"), [Run](AFFDuelArena& A)
    {
        Run->PlayerId = A.State->GetPersistentPlayerId();
        return A.Homestead->Home.Life == 1;
    });
    Defeat(2);
    Wait(TEXT("pre-anchor spawn"), [this](AFFDuelArena& A)
    {
        TestTrue(TEXT("Return to the original start"), FVector::Dist2D(A.Player->GetActorLocation(), A.Home.GetLocation()) < 5.);
        TestTrue(TEXT("No empty cache"), A.Homestead->Home.Caches.IsEmpty());
        return true;
    });

    Interact(FVector(-1840, -330, 0));
    Interact(FVector(-1840, 330, 0));
    Interact(FVector(385, -538, 0));
    Interact(FVector(394, 562, 0));
    Interact(FVector(941, 261, 0));
    Press(EKeys::One);
    Press(EKeys::G);
    Press(EKeys::I);
    Wait(TEXT("craft and equip"), [](AFFDuelArena& A) { return A.State->GetInventory().IsEquipped(); });
    Press(EKeys::H);
    Press(EKeys::Enter);
    Wait(TEXT("block court placement"), [this](AFFDuelArena& A)
    {
        TestFalse(TEXT("No building inside the court"), A.Homestead->Home.Has(EFFPiece::Foundation));
        TestEqual(TEXT("No invalid build cost"), A.State->GetInventory().GetCount(EFFItem::Timber), 3);
        return true;
    });
    Move(FVector(-3100, 0, 100));
    Press(EKeys::Enter);
    Press(EKeys::Enter);
    Move(FVector(-2950, 500, 100));
    Press(EKeys::Enter);
    Move(FVector(-2950, -500, 100));
    Press(EKeys::Enter);
    Move(FVector(-3725, 650, 100));
    Press(EKeys::Enter);
    Wait(TEXT("all five pieces"), [this](AFFDuelArena& A)
    {
        const auto& World = A.Homestead->Home;
        TestTrue(TEXT("Shelter secured"), World.Has(EFFPiece::Shelter));
        TestTrue(TEXT("Storage placed"), World.Has(EFFPiece::Chest));
        TestTrue(TEXT("Fire placed"), World.Has(EFFPiece::Fire));
        TestTrue(TEXT("Home established"), World.Has(EFFPiece::Anchor));
        TestTrue(TEXT("Placement costs and equipment reconcile"), World.IsValid(A.State->GetInventory()));
        return World.Has(EFFPiece::Anchor);
    });
    Interact(FVector(-3400, 650, 0));
    Press(EKeys::Enter);
    Wait(TEXT("locked travel"), [this](AFFDuelArena& A)
    {
        TestTrue(TEXT("Cannot travel before discovery"), A.Player->GetActorLocation().X < -3000 && !A.Homestead->Home.bFieldActive);
        return true;
    });
    Interact(FVector(-32, 940, 0));
    Wait(TEXT("daytime resource check"), [this](AFFDuelArena& A)
    {
        TestFalse(TEXT("Daytime harvest rejected"), A.State->GetInventory().IsClaimed(5));
        return true;
    });
    Interact(FVector(-2625, -500, 0));
    Wait(TEXT("campfire until night"), [](AFFDuelArena& A) { return A.Homestead->Available(5); });
    Interact(FVector(-32, 940, 0));
    Interact(FVector(-2625, 500, 0));
    Press(EKeys::Three);
    Press(EKeys::R);
    Wait(TEXT("store one herb"), [](AFFDuelArena& A) { return A.Homestead->Home.GetStored(EFFItem::Herb) == 1; });
    Move(FVector(-1250, 199, 100));
    Press(EKeys::V);
    Press(EKeys::E);
    Wait(TEXT("physical discovery"), [this](AFFDuelArena& A)
    {
        TestEqual(TEXT("No distant withdrawal"), A.Homestead->Home.GetStored(EFFItem::Herb), 1);
        return A.Homestead->Home.bFieldActive;
    });

    Defeat(3);
    Wait(TEXT("resource cache and home spawn"), [this, Run](AFFDuelArena& A)
    {
        const auto& World = A.Homestead->Home;
        const auto& Items = A.State->GetInventory();
        TestTrue(TEXT("Respawn by home anchor"), FVector::Dist2D(A.Player->GetActorLocation(), World.GetLocation(EFFPiece::Anchor)) < 350.);
        TestTrue(TEXT("Equipped sword retained with one penalty"), Items.IsEquipped() && Items.GetDurability() == 18);
        TestEqual(TEXT("Crafting skill retained"), Items.GetProficiency(), 1);
        TestEqual(TEXT("Carried herb moved"), Items.GetCount(EFFItem::Herb), 0);
        TestEqual(TEXT("Stored herb retained"), World.GetStored(EFFItem::Herb), 1);
        TestTrue(TEXT("Death checkpoint exists"), UFFWorkshopSaveGame::ExistsHome(false, Run->Slot));
        if (World.Caches.Num() != 1) { return false; }
        Run->Drop = World.Caches[0].Id;
        TestTrue(TEXT("Nearest anchor eligible"), World.Caches[0].bHadFieldAnchor);
        return true;
    });
    Wait(TEXT("reopen world"), [Map](AFFDuelArena& A)
    {
        UGameplayStatics::OpenLevel(&A, FName(*Map));
        return true;
    });
    Wait(TEXT("new identity"), [Run](AFFDuelArena& A) { return A.State->GetPersistentPlayerId() != Run->PlayerId; });
    Press(EKeys::L);
    Wait(TEXT("resume recovery"), [Run](AFFDuelArena& A)
    {
        const auto& World = A.Homestead->Home;
        return A.State->GetPersistentPlayerId() == Run->PlayerId && World.Caches.Num() == 1 && World.Caches[0].Id == Run->Drop
            && World.Life == 3 && World.bFieldActive && World.Has(EFFPiece::Shelter) && World.Has(EFFPiece::Fire)
            && World.GetStored(EFFItem::Herb) == 1 && A.State->GetInventory().GetDurability() == 18 && A.Homestead->Available(5);
    });
    // Die again in the same spot before claiming the first drop.
    Interact(FVector(-44, -915, 0));
    Defeat(4);
    Press(EKeys::L);
    Wait(TEXT("both drops after a second death and reload"), [this, Run](AFFDuelArena& A)
    {
        const auto& Home = A.Homestead->Home;
        if (Home.Caches.Num() != 2) { return false; }
        TestTrue(TEXT("Original marker retained"), Home.Caches[0].Id == Run->Drop);
        TestTrue(TEXT("Individually reachable drops"), FVector::Dist2D(Home.Caches[0].Location, Home.Caches[1].Location) >= 135.);
        TestEqual(TEXT("One additional penalty"), A.State->GetInventory().GetDurability(), 16);
        return true;
    });
    Interact(FVector(-3400, 650, 0));
    Wait(TEXT("blocked arrival"), [this](AFFDuelArena& A)
    {
        auto* Camp = A.Homestead.Get();
        TestTrue(TEXT("Travel requires a live source"), Camp->Menu == EFFCampMenu::Travel);
        auto* Wall = NewObject<UBoxComponent>(Camp);
        Wall->SetBoxExtent(FVector(420, 420, 200));
        Wall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Wall->SetCollisionResponseToAllChannels(ECR_Block);
        Wall->SetWorldLocation(Camp->GetActorLocation() + FVector(0, 0, 175));
        Wall->RegisterComponent();
        const FVector Start = A.Player->GetActorLocation();
        const FFFInventory Before = A.State->GetInventory();
        Camp->Travel();
        TestTrue(TEXT("Blocked destination cannot move player"), A.Player->GetActorLocation().Equals(Start));
        TestTrue(TEXT("Inventory unchanged on rejected travel"), Before == A.State->GetInventory());
        Wall->DestroyComponent();
        return true;
    });
    Press(EKeys::Enter);
    Wait(TEXT("court arrival"), [this](AFFDuelArena& A)
    {
        if (FVector::Dist2D(A.Player->GetActorLocation(), A.Homestead->GetActorLocation()) > 350.) { return false; }
        TestEqual(TEXT("Travel keeps the sword"), A.State->GetInventory().GetDurability(), 16);
        const FVector Point = A.Homestead->Home.Caches.Last().Location;
        A.Player->SetActorLocation(Point + FVector(-225, -86, 100));
        A.PC->SetControlRotation(FRotator(-15, 0, 0));
        return true;
    });
    AddCommand(new FWaitLatentCommand(.15f));
    Press(EKeys::E);
    Wait(TEXT("recover the newer drop"), [Run](AFFDuelArena& A)
    {
        if (A.Homestead->Home.Caches.Num() != 1 || A.Homestead->Home.Caches[0].Id != Run->Drop) { return false; }
        const FVector Point = A.Homestead->Home.Caches[0].Location;
        A.Player->SetActorLocation(Point + FVector(-225, -86, 100));
        A.PC->SetControlRotation(FRotator(-15, 0, 0));
        return true;
    });
    AddCommand(new FWaitLatentCommand(.15f));
    Press(EKeys::E);
    Press(EKeys::E);
    Press(EKeys::L);
    Wait(TEXT("exactly one pickup and no repeated penalty"), [](AFFDuelArena& A)
    {
        return A.Homestead->Home.Caches.IsEmpty() && A.State->GetInventory().GetCount(EFFItem::Herb) == 3
            && A.State->GetInventory().GetDurability() == 16 && A.Homestead->Home.GetStored(EFFItem::Herb) == 1;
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
