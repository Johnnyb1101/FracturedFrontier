#if WITH_DEV_AUTOMATION_TESTS

#include "Combat/FFCombatComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFCampPiece.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Persistence/FFRegionSave.h"
#include "Player/FFPlayerState.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"
#include "Workshop/FFWorkshopSite.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionHomePlayTest, "FracturedFrontier.Region.PlayableHome",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFRegionHomePlayTest::RunTest(const FString& Parameters)
{
    const FString Map = TEXT("/Game/FracturedFrontier/Region/L_FFRegion");
    if (!AutomationOpenMap(Map, true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        const FString Slot = TEXT("FF_Region_Boss_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        TWeakObjectPtr<AFFRegionSession> FirstSession;
        FFRegionSave::FRecord Saved;
        float WalkSpeed = 0.f;
        float SprintSpeed = 0.f;
        float MaxStamina = 0.f;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();

    using FCheck = TFunction<bool(AFFRegionSession&)>;
    auto Wait = [this, Run](const FString& Description, FCheck Check, double Limit = 5.)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, Description, Check, Limit, Start = -1.]() mutable
        {
            if (Run->bFailed)
            {
                return true;
            }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Session = World ? Cast<AFFRegionSession>(
                UGameplayStatics::GetActorOfClass(World, AFFRegionSession::StaticClass())) : nullptr;
            if (Session && Session->bReady && Session->PC.IsValid() && Session->Player.IsValid()
                && Session->State.IsValid() && Session->Camp)
            {
                Session->Slot = Run->Slot;
                if (Check(*Session))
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
                AddError(FString::Printf(TEXT("Valley home timed out waiting for %s. Feedback: %s"),
                    *Description, Session ? *Session->Feedback : TEXT("session unavailable")));
            }
            return Run->bFailed;
        }));
    };
    auto Key = [this, Wait](FKey Button, EInputEvent Event)
    {
        Wait(Button.ToString(), [Button, Event](AFFRegionSession& Session)
        {
            Session.PC->InputKey(FInputKeyEventArgs::CreateSimulated(Button, Event, Event == IE_Pressed ? 1.f : 0.f));
            return true;
        });
        AddCommand(new FWaitLatentCommand(.04f));
    };
    auto Press = [Key](FKey Button)
    {
        Key(Button, IE_Pressed);
        Key(Button, IE_Released);
    };
    auto PositionPlayer = [](AFFRegionSession& Session, const FVector& Point, double Pitch)
    {
        Session.Player->GetCharacterMovement()->StopMovementImmediately();
        Session.Player->SetActorLocationAndRotation(Point, FRotator::ZeroRotator, false, nullptr, ETeleportType::TeleportPhysics);
        Session.PC->SetControlRotation(FRotator(Pitch, 0., 0.));
    };
    auto Move = [Wait, PositionPlayer](const FVector& Point)
    {
        Wait(TEXT("stand on the valley floor"), [Point, PositionPlayer, bMoved = false](AFFRegionSession& Session) mutable
        {
            if (!bMoved)
            {
                PositionPlayer(Session, Point, -15.);
                bMoved = true;
                return false;
            }
            return Session.Player->GetCharacterMovement()->IsMovingOnGround();
        });
    };
    auto FindSite = [](AFFRegionSession& Session, int32 SiteId) -> AFFWorkshopSite*
    {
        for (TActorIterator<AFFWorkshopSite> It(Session.GetWorld()); It; ++It)
        {
            if (It->SiteId == SiteId)
            {
                return *It;
            }
        }
        return nullptr;
    };
    auto AimAt = [Wait, PositionPlayer](const FString& Description, TFunction<AActor*(AFFRegionSession&)> Find)
    {
        Wait(Description, [Find, PositionPlayer, bMoved = false](AFFRegionSession& Session) mutable
        {
            AActor* Actor = Find(Session);
            if (!Actor)
            {
                return false;
            }
            if (!bMoved)
            {
                // Let the third-person camera settle before sending the interaction input.
                PositionPlayer(Session, Actor->GetActorLocation() + FVector(-215., -65., 96.), -15.);
                bMoved = true;
                return false;
            }
            AActor* Target = nullptr;
            return Session.Player->FindInteractionTarget(Target) == EFFInteractionResult::Success && Target == Actor;
        });
    };
    auto UseSite = [AimAt, FindSite, Press](int32 SiteId)
    {
        AimAt(FString::Printf(TEXT("aim at site %d"), SiteId), [FindSite, SiteId](AFFRegionSession& Session)
        {
            return FindSite(Session, SiteId);
        });
        Press(EKeys::E);
    };
    auto UsePiece = [AimAt, Press](EFFPiece Piece)
    {
        AimAt(FString::Printf(TEXT("aim at home piece %d"), static_cast<int32>(Piece)), [Piece](AFFRegionSession& Session) -> AActor*
        {
            for (TActorIterator<AFFCampPiece> It(Session.GetWorld()); It; ++It)
            {
                if (It->GetKind() == Piece && It->OnUse.IsBound())
                {
                    return *It;
                }
            }
            return nullptr;
        });
        Press(EKeys::E);
    };
    auto Build = [Wait, Move, Press](EFFPiece Piece, FKey Selection, const FVector& Stand)
    {
        Move(Stand);
        Press(Selection);
        Press(EKeys::Enter);
        Wait(FString::Printf(TEXT("place home piece %d"), static_cast<int32>(Piece)), [Piece](AFFRegionSession& Session)
        {
            return Session.Camp->Home.Has(Piece);
        });
    };
    auto VerifyMaterials = [this, Wait](const FString& Step, int32 Ore, int32 Stashed, int32 Timber, int32 Stored)
    {
        Wait(Step, [this, Step, Ore, Stashed, Timber, Stored](AFFRegionSession& Session)
        {
            const auto& Items = Session.State->GetInventory();
            TestEqual(Step + TEXT(" pack ore"), Items.GetCount(EFFItem::Ore), Ore);
            TestEqual(Step + TEXT(" forge stash ore"), Items.GetCount(EFFItem::Ore, true), Stashed);
            TestEqual(Step + TEXT(" pack timber"), Items.GetCount(EFFItem::Timber), Timber);
            TestEqual(Step + TEXT(" chest ore"), Session.Camp->Home.GetStored(EFFItem::Ore), Stored);
            return true;
        });
    };

    Wait(TEXT("new home journey"), [this, Run](AFFRegionSession& Session)
    {
        Run->FirstSession = &Session;
        Run->WalkSpeed = Session.Player->GetCharacterMovement()->MaxWalkSpeed;
        const auto* Combat = Session.Player->FindComponentByClass<UFFCombatComponent>();
        if (!TestNotNull(TEXT("Valley player has a stamina component"), Combat))
        {
            Run->bFailed = true;
            return true;
        }
        Run->MaxStamina = Combat->GetMaxStamina();
        TestEqual(TEXT("Home belongs to the new player"), Session.Camp->Home.Owner, Session.State->GetPersistentPlayerId());
        TestFalse(TEXT("The new valley has no foundation"), Session.Camp->Home.Has(EFFPiece::Foundation));
        return true;
    });

    const FVector Bridge(1730., 0., 96.);
    const FVector Ridge(2700., 0., 260.);
    const FVector ShelteredPath(2700., -850., 96.);
    Move(ShelteredPath);
    Key(EKeys::LeftShift, IE_Pressed);
    Wait(TEXT("normal sprint on the sheltered path"), [Run](AFFRegionSession& Session)
    {
        Run->SprintSpeed = Session.Player->GetCharacterMovement()->MaxWalkSpeed;
        return Run->SprintSpeed > Run->WalkSpeed;
    });
    Key(EKeys::LeftShift, IE_Released);
    auto VerifyTravelSpeeds = [this, Run, Wait, Move, Key, Bridge, Ridge, ShelteredPath](bool bVigor)
    {
        const FVector Points[] = {Bridge, Ridge, ShelteredPath};
        const TCHAR* Landmarks[] = {TEXT("bridge"), TEXT("ridge"), TEXT("sheltered path")};
        for (int32 Index = 0; Index < UE_ARRAY_COUNT(Points); ++Index)
        {
            const FString Step = FString::Printf(TEXT("%s %s Hearth's Vigor"), Landmarks[Index],
                bVigor ? TEXT("with") : TEXT("without"));
            Move(Points[Index]);
            Wait(Step + TEXT(" walk"), [this, Run, Step, bVigor](AFFRegionSession& Session)
            {
                TestEqual(Step + TEXT(" has expected vigor"), Session.VigorSeconds > 0.f, bVigor);
                TestEqual(Step + TEXT(" has normal walking speed"),
                    Session.Player->GetCharacterMovement()->MaxWalkSpeed, Run->WalkSpeed);
                return true;
            });
            Key(EKeys::LeftShift, IE_Pressed);
            Wait(Step + TEXT(" sprint"), [this, Run, Step](AFFRegionSession& Session)
            {
                TestEqual(Step + TEXT(" has normal sprint speed"),
                    Session.Player->GetCharacterMovement()->MaxWalkSpeed, Run->SprintSpeed);
                return true;
            });
            Key(EKeys::LeftShift, IE_Released);
        }
    };
    VerifyTravelSpeeds(false);

    for (const int32 SiteId : {0, 1, 2, 3})
    {
        UseSite(SiteId);
        Wait(FString::Printf(TEXT("claim site %d"), SiteId), [SiteId](AFFRegionSession& Session)
        {
            return Session.State->GetInventory().IsClaimed(SiteId);
        });
    }
    VerifyMaterials(TEXT("All two-unit sites collected"), 4, 0, 4, 0);
    Wait(TEXT("check the full load"), [this](AFFRegionSession& Session)
    {
        TestEqual(TEXT("All gathering materials fit in the pack"), Session.State->GetInventory().GetWeight(), 12);
        return true;
    });
    Press(EKeys::E);
    VerifyMaterials(TEXT("Repeated timber collection"), 4, 0, 4, 0);
    UseSite(7);
    Press(EKeys::R);
    VerifyMaterials(TEXT("One ore reserved in the forge stash"), 3, 1, 4, 0);
    Press(EKeys::I);

    Move(FVector(-475., 0., 96.));
    Press(EKeys::H);
    Press(EKeys::One);
    Press(EKeys::Enter);
    Wait(TEXT("reject a foundation across the trail"), [this](AFFRegionSession& Session)
    {
        TestFalse(TEXT("The trail remains clear of foundations"), Session.Camp->Home.Has(EFFPiece::Foundation));
        return true;
    });
    VerifyMaterials(TEXT("Rejected placement has no cost"), 3, 1, 4, 0);
    const FVector FoundationStand(-475., 975., 96.);
    Build(EFFPiece::Foundation, EKeys::One, FoundationStand);
    Build(EFFPiece::Shelter, EKeys::Two, FoundationStand);
    const FVector ChestStand(325., 975., 96.);
    Build(EFFPiece::Chest, EKeys::Three, ChestStand);
    Move(FVector(435., 910., 96.));
    Press(EKeys::Three);
    Press(EKeys::BackSpace);
    Wait(TEXT("dismantle the empty chest"), [](AFFRegionSession& Session)
    {
        return !Session.Camp->Home.Has(EFFPiece::Chest);
    });
    VerifyMaterials(TEXT("Dismantling the chest refunds its timber"), 3, 1, 2, 0);
    Build(EFFPiece::Chest, EKeys::Three, ChestStand);
    Build(EFFPiece::Fire, EKeys::Four, FVector(-875., 975., 96.));
    Build(EFFPiece::Anchor, EKeys::Five, FVector(-325., 1500., 96.));
    VerifyMaterials(TEXT("Complete home paid only from the pack"), 1, 1, 1, 0);

    UsePiece(EFFPiece::Chest);
    Press(EKeys::One);
    Press(EKeys::R);
    VerifyMaterials(TEXT("Home chest and forge stash can each hold one ore"), 0, 1, 1, 1);
    Press(EKeys::V);
    VerifyMaterials(TEXT("Chest withdrawal leaves forge stash alone"), 1, 1, 1, 0);
    Press(EKeys::I);

    UseSite(7);
    Press(EKeys::One);
    Wait(TEXT("forge requires the ore in the pack"), [this](AFFRegionSession& Session)
    {
        TestEqual(TEXT("Crafting does not draw from the forge stash"), Session.State->GetInventory().GetCount(EFFItem::Sword), 0);
        return true;
    });
    VerifyMaterials(TEXT("Failed craft has no cost"), 1, 1, 1, 0);
    Press(EKeys::V);
    Press(EKeys::One);
    Press(EKeys::G);
    Wait(TEXT("craft and equip the iron sword"), [](AFFRegionSession& Session)
    {
        return Session.State->GetInventory().IsEquipped();
    });
    Press(EKeys::I);
    VerifyMaterials(TEXT("Home and sword consume all materials"), 0, 0, 0, 0);

    UsePiece(EFFPiece::Fire);
    Wait(TEXT("rest at the fire for Hearth's Vigor"), [this, Run](AFFRegionSession& Session)
    {
        if (Session.VigorSeconds <= 0.f)
        {
            return false;
        }
        TestTrue(TEXT("Rest grants ten minutes of Hearth's Vigor"), Session.VigorSeconds > 590.f && Session.VigorSeconds <= 600.f);
        const auto* Combat = Session.Player->FindComponentByClass<UFFCombatComponent>();
        if (TestNotNull(TEXT("Rested player has a stamina component"), Combat))
        {
            TestEqual(TEXT("Hearth's Vigor adds ten maximum stamina"), Combat->GetMaxStamina(), Run->MaxStamina + 10.f);
        }
        return true;
    });
    VerifyTravelSpeeds(true);
    Press(EKeys::K);
    Wait(TEXT("save and reopen the completed home"), [this, Run, Map](AFFRegionSession& Session)
    {
        if (Session.HasPendingManualSave())
        {
            return false;
        }
        if (!TestTrue(TEXT("K saved a readable completed home"), FFRegionSave::Load(Run->Slot, Run->Saved) == FFRegionSave::EResult::Success))
        {
            Run->bFailed = true;
            return true;
        }
        TestEqual(TEXT("Saved world ID"), Run->Saved.WorldId, Session.WorldId);
        TestEqual(TEXT("Saved home owner"), Run->Saved.Home.Owner, Session.State->GetPersistentPlayerId());
        TestTrue(TEXT("Saved Hearth's Vigor remains active"), Run->Saved.VigorSeconds > 0.f);
        UGameplayStatics::OpenLevel(&Session, FName(*Map));
        return true;
    });
    Wait(TEXT("fresh session before explicit load"), [this, Run](AFFRegionSession& Session)
    {
        if (Run->FirstSession.Get() == &Session)
        {
            return false;
        }
        TestFalse(TEXT("Fresh session starts without the home"), Session.Camp->Home.Has(EFFPiece::Foundation));
        return true;
    }, 15.);
    Press(EKeys::L);
    Wait(TEXT("restore home and sword"), [this, Run](AFFRegionSession& Session)
    {
        if (Session.State->GetPersistentPlayerId() != Run->Saved.PlayerId)
        {
            return false;
        }
        const auto& Home = Session.Camp->Home;
        const auto& Items = Session.State->GetInventory();
        TestEqual(TEXT("Restored world ID"), Session.WorldId, Run->Saved.WorldId);
        TestEqual(TEXT("Restored home owner"), Home.Owner, Run->Saved.PlayerId);
        TestTrue(TEXT("Restored location"), Session.Player->GetActorLocation().Equals(Run->Saved.Position, 5.));
        TestTrue(TEXT("Restored inventory and crafting progress"), Items == Run->Saved.Inventory);
        TestTrue(TEXT("The restored sword is equipped"), Items.IsEquipped());
        TestTrue(TEXT("Hearth's Vigor continued from the save"), Session.VigorSeconds > 0.f
            && Session.VigorSeconds <= Run->Saved.VigorSeconds);
        for (int32 Index = 0; Index < FFFHomestead::PieceCount; ++Index)
        {
            const auto Piece = static_cast<EFFPiece>(Index);
            TestTrue(TEXT("Restored home piece is present"), Home.Has(Piece));
            TestEqual(TEXT("Restored home piece ID"), Home.PieceIds[Index], Run->Saved.Home.PieceIds[Index]);
            TestEqual(TEXT("Restored home piece location"), Home.GetLocation(Piece), Run->Saved.Home.GetLocation(Piece));
        }
        for (const int32 SiteId : {0, 1, 2, 3})
        {
            TestTrue(TEXT("Gathering claim survives spending and reload"), Items.IsClaimed(SiteId));
        }
        return true;
    });
    UseSite(1);
    VerifyMaterials(TEXT("A restored exhausted deposit still yields nothing"), 0, 0, 0, 0);

    AddCommand(new FFunctionLatentCommand([Run]()
    {
        FFRegionSave::RemoveTemporary(Run->Slot);
        return true;
    }));
    return true;
}

#endif
