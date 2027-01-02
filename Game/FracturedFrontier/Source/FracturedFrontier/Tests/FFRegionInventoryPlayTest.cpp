#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Layout/WidgetPath.h"
#include "GameFramework/PlayerInput.h"
#include "Input/Events.h"
#include "Input/HittestGrid.h"
#include "Widgets/SWindow.h"
#include "Input/Reply.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/Geometry.h"
#include "Misc/AutomationTest.h"
#include "Player/FFPlayerState.h"
#include "Region/FFRegionInventory.h"
#include "Region/FFRegionSession.h"
#include "Tests/AutomationCommon.h"
#include "UnrealClient.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionInventoryPlayTest, "FracturedFrontier.Region.InventoryMenu",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFRegionInventoryPlayTest::RunTest(const FString& Parameters)
{
    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/Region/L_FFRegion"), true))
    {
        AddError(TEXT("Could not open the valley"));
        return false;
    }

    struct FRun
    {
        const FString Slot = TEXT("FF_Region_Pack_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        TWeakObjectPtr<AFFRegionSession> Session;
        bool bFailed = false;
    };
    const auto Run = MakeShared<FRun>();

    using FStep = TFunction<bool(AFFRegionSession&)>;
    auto Wait = [this, Run](const TCHAR* Description, FStep Step)
    {
        AddCommand(new FFunctionLatentCommand([this, Run, Description, Step, Start = -1.]() mutable
        {
            if (Run->bFailed) { return true; }
            UWorld* World = AutomationCommon::GetAnyGameWorld();
            auto* Session = World ? Cast<AFFRegionSession>(
                UGameplayStatics::GetActorOfClass(World, AFFRegionSession::StaticClass())) : nullptr;
            if (Session && Session->bReady && Session->PC.IsValid() && Session->State.IsValid()
                && Session->InventoryPanel.IsValid())
            {
                Run->Session = Session;
                Session->Slot = Run->Slot;
                if (Step(*Session)) { return true; }
            }
            if (Start < 0.) { Start = FPlatformTime::Seconds(); }
            if (FPlatformTime::Seconds() - Start > 5.)
            {
                Run->bFailed = true;
                AddError(FString::Printf(TEXT("Inventory timed out waiting for %s"), Description));
            }
            return Run->bFailed;
        }));
    };
    // Optional rendered check for the same real inputs. The normal suite runs with NullRHI.
    const bool bRendered = FParse::Param(FCommandLine::Get(), TEXT("FFInventoryScreenshots")) && FApp::CanEverRender();
    auto Capture = [this, bRendered](const TCHAR* Name)
    {
        if (!bRendered) { return; }
        AddCommand(new FWaitLatentCommand(.14f));
        AddCommand(new FFunctionLatentCommand([Name]
        {
            FScreenshotRequest::RequestScreenshot(FString(Name), true, false);
            return true;
        }));
        AddCommand(new FWaitLatentCommand(.1f));
    };
    auto Key = [this, Wait](FKey Button, EInputEvent Event)
    {
        Wait(TEXT("send a player input event"), [Button, Event](AFFRegionSession& Session)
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
    auto IsOpen = [](AFFRegionSession& Session)
    {
        return Session.IsEquipmentMenuOpen() && Session.PC->IsPaused();
    };
    auto IsClosed = [](AFFRegionSession& Session)
    {
        return !Session.IsEquipmentMenuOpen() && !Session.PC->IsPaused();
    };

    // Use the panel's reference size so these gestures are independent of the automation window.
    const FGeometry Geometry = FGeometry::MakeRoot(FVector2D(866., 476.), FSlateLayoutTransform());
    const FVector2D SwordCell(50., 139.);
    const FVector2D TimberCell(191., 139.);
    const FVector2D MainOne(560., 410.);
    const FVector2D OffTwo(635., 410.);
    const FVector2D MainThree(710., 410.);
    auto Pointer = [](FVector2D Point, FVector2D Last, bool bHeld, FKey EffectingButton)
    {
        static const TSet<FKey> Held{EKeys::LeftMouseButton};
        static const TSet<FKey> Released;
        return FPointerEvent(FSlateApplication::CursorPointerIndex, Point, Last, bHeld ? Held : Released, EffectingButton, 0.f, FModifierKeysState());
    };
    auto Down = [Geometry, Pointer](SFFRegionInventory& Panel, FVector2D Point)
    {
        return Panel.OnMouseButtonDown(Geometry, Pointer(Point, Point, true, EKeys::LeftMouseButton)).IsEventHandled();
    };
    auto Move = [Geometry, Pointer](SFFRegionInventory& Panel, FVector2D From, FVector2D To)
    {
        Panel.OnMouseMove(Geometry, Pointer(To, From, true, FKey()));
    };
    auto Up = [Geometry, Pointer](SFFRegionInventory& Panel, FVector2D Point)
    {
        Panel.OnMouseButtonUp(Geometry, Pointer(Point, Point, false, EKeys::LeftMouseButton));
    };

    Press(EKeys::Tab);
    Wait(TEXT("open and pause the empty pack"), IsOpen);
    Wait(TEXT("inspect the empty pack"), [this](AFFRegionSession& Session)
    {
        const FFFEquipmentView View = Session.GetEquipmentView();
        TestEqual(TEXT("A fresh Journey has 30 available cells"), View.Inventory.GetPackCapacity(), 30);
        TestEqual(TEXT("A fresh Journey has no occupied cells"), View.Inventory.GetSlots(), 0);
        TestTrue(TEXT("The empty pack owns no equipment"), View.Owned.IsEmpty());
        return true;
    });
    Capture(TEXT("InventoryEmpty"));
    Press(EKeys::Tab);
    Wait(TEXT("close the empty pack"), IsClosed);
    Wait(TEXT("prepare sword and timber in the isolated Journey"), [this, Run](AFFRegionSession& Session)
    {
        FFFInventory& Items = Session.State->EditInventory();
        Run->bFailed = !TestTrue(TEXT("Forge a sword and leave one timber in the pack"),
            Items.TryGather(0, Items.GetRevision()).IsEmpty()
            && Items.TryGather(2, Items.GetRevision()).IsEmpty()
            && Items.TryCraft(EFFRecipe::Forge, false, Items.GetRevision()).IsEmpty()
            && Items.TryGather(1, Items.GetRevision()).IsEmpty()
            && Items.TryGather(4, Items.GetRevision()).IsEmpty()
            && Items.TryCraft(EFFRecipe::Brew, false, Items.GetRevision()).IsEmpty()
            && Items.TryGather(5, Items.GetRevision()).IsEmpty()
            && Items.GetCount(EFFItem::Sword) == 1 && Items.GetCount(EFFItem::Timber) == 1);
        TestEqual(TEXT("Five occupied pack cells"), Items.GetSlots(), 5);
        TestEqual(TEXT("Pack weight reflects all five stacks"), Items.GetWeight(), 14);
        return true;
    });
    Press(EKeys::Tab);
    Wait(TEXT("open the populated pack"), IsOpen);
    Capture(TEXT("InventoryPopulated"));
    Wait(TEXT("select Controls"), [Down, Up](AFFRegionSession& Session)
    {
        Down(*Session.InventoryPanel, FVector2D(100., 72.));
        Up(*Session.InventoryPanel, FVector2D(100., 72.));
        return true;
    });
    Capture(TEXT("InventoryControls"));
    Press(EKeys::Three);
    Wait(TEXT("return to Pack"), [this, Down, Up](AFFRegionSession& Session)
    {
        TestTrue(TEXT("Controls help cannot change a binding"), Session.GetEquipmentView().Bindings[2].IsNone());
        Down(*Session.InventoryPanel, FVector2D(44., 72.));
        Up(*Session.InventoryPanel, FVector2D(44., 72.));
        return true;
    });
    Wait(TEXT("select timber"), [this, Down, Up, TimberCell](AFFRegionSession& Session)
    {
        auto& Panel = *Session.InventoryPanel;
        TestTrue(TEXT("The native presenter handles a click on timber"), Down(Panel, TimberCell));
        Up(Panel, TimberCell);
        return true;
    });
    Press(EKeys::One);

    const FName IronSwordId(TEXT("Item.Sword.Iron"));
    Wait(TEXT("drag the sword to the main-hand slot"), [this, Down, Move, Up, SwordCell, MainThree, IronSwordId, bRendered, Pointer](AFFRegionSession& Session)
    {
        const FFFEquipmentView Before = Session.GetEquipmentView();
        TestTrue(TEXT("Pressing 1 with timber selected leaves both main slots unassigned"),
            Before.Bindings[0].IsNone() && Before.Bindings[2].IsNone());

        auto& Panel = *Session.InventoryPanel;
        if (bRendered)
        {
            // Exercise Slate's real pointer routing and capture against the scaled viewport.
            auto& Slate = FSlateApplication::Get();
            const auto Window = Slate.FindWidgetWindow(Session.InventoryPanel.ToSharedRef());
            if (!Window)
            {
                AddError(TEXT("The inventory is missing from the viewport"));
                return true;
            }
            const auto Frame = SFFRegionInventory::DesignGeometry(Panel.GetTickSpaceGeometry());
            const FVector2D Start = Frame.LocalToAbsolute(SwordCell);
            const FVector2D End = Frame.LocalToAbsolute(MainThree);
            // A widget-only path lacks per-widget pointer information. Hit test each endpoint.
            auto Source = Window->GetHittestGrid().GetBubblePath(Start, 0.f, false);
            auto Target = Window->GetHittestGrid().GetBubblePath(End, 0.f, false);
            const FWidgetPath Path(Source);
            const FWidgetPath Destination(Target);
            if (!Path.ContainsWidget(&Panel) || !Destination.ContainsWidget(&Panel))
            {
                AddError(TEXT("The pack or hand card is not hit-testable"));
                return true;
            }
            Slate.RoutePointerDownEvent(Path, Pointer(Start, Start, true, EKeys::LeftMouseButton));
            TestTrue(TEXT("Sword press captures the pointer"), Panel.HasMouseCapture());
            Slate.RoutePointerMoveEvent(Destination, Pointer(End, Start, true, FKey()), false);
            Slate.RoutePointerUpEvent(Destination, Pointer(End, End, false, EKeys::LeftMouseButton));
            TestFalse(TEXT("Dropping releases the pointer"), Panel.HasMouseCapture());
        }
        else
        {
            TestTrue(TEXT("The native presenter handles a press on the sword"), Down(Panel, SwordCell));
            Move(Panel, SwordCell, MainThree);
            Up(Panel, MainThree);
        }

        const FFFEquipmentView After = Session.GetEquipmentView();
        TestEqual(TEXT("Dropping the sword on 3 assigns slot 3"), After.Bindings[2], IronSwordId);
        TestTrue(TEXT("Assigning leaves both hands inactive"),
            After.ActiveMain == EFFQuickSlot::None && After.ActiveOff == EFFQuickSlot::None);
        TestFalse(TEXT("An assignment leaves the sword in the pack"), After.Inventory.IsEquipped());
        return true;
    });
    Capture(TEXT("InventoryAssigned"));
    Wait(TEXT("reject an off-hand drop"), [this, Down, Move, Up, SwordCell, OffTwo, IronSwordId](AFFRegionSession& Session)
    {
        const FFFEquipmentView Before = Session.GetEquipmentView();
        auto& Panel = *Session.InventoryPanel;
        Down(Panel, SwordCell);
        Move(Panel, SwordCell, OffTwo);
        Up(Panel, OffTwo);
        const FFFEquipmentView After = Session.GetEquipmentView();
        TestTrue(TEXT("The incompatible drop preserves slot 3, the empty off hand and the equipment stamp"),
            After.Bindings[2] == IronSwordId && After.Bindings[1].IsNone() && After.Stamp == Before.Stamp);
        return true;
    });
    Capture(TEXT("InventoryOffHand"));
    Key(EKeys::BackSpace, IE_Pressed);
    Wait(TEXT("simulate focus loss while holding clear"), [](AFFRegionSession& Session)
    {
        if (!Session.PC->IsInputKeyDown(EKeys::BackSpace)) { return false; }
        Session.PC->PlayerInput->FlushPressedKeys();
        return true;
    });
    AddCommand(new FWaitLatentCommand(.08f));
    Wait(TEXT("focus loss cannot clear a binding"), [this, IronSwordId](AFFRegionSession& Session)
    {
        TestTrue(TEXT("Focus loss preserves the pack and the sword assignment"),
            Session.IsEquipmentMenuOpen() && Session.GetEquipmentView().Bindings[2] == IronSwordId);
        return true;
    });
    Wait(TEXT("start a second main-hand drag"), [Down, Move, SwordCell, MainOne](AFFRegionSession& Session)
    {
        auto& Panel = *Session.InventoryPanel;
        Down(Panel, SwordCell);
        Move(Panel, SwordCell, MainOne);
        return true;
    });
    Press(EKeys::Tab);
    Wait(TEXT("close the pack during the drag"), IsClosed);
    Press(EKeys::Tab);
    Wait(TEXT("reopen the pack after cancellation"), IsOpen);
    Wait(TEXT("release the old drag over slot 1"), [this, Up, MainOne, IronSwordId](AFFRegionSession& Session)
    {
        Up(*Session.InventoryPanel, MainOne);
        const FFFEquipmentView View = Session.GetEquipmentView();
        TestTrue(TEXT("Closing during a drag prevents the late release from changing assignments"),
            View.Bindings[0].IsNone() && View.Bindings[2] == IronSwordId);
        return true;
    });
    Press(EKeys::Tab);
    Wait(TEXT("return to play"), IsClosed);
    Press(EKeys::Three);
    Wait(TEXT("activate the assigned sword in play"), [this](AFFRegionSession& Session)
    {
        const FFFEquipmentView View = Session.GetEquipmentView();
        TestTrue(TEXT("Pressing 3 in play activates the assigned main-hand sword in its carried position"),
            View.ActiveMain == EFFQuickSlot::Main3 && View.Inventory.IsEquipped() && !View.bDrawn);
        TestTrue(TEXT("Activation leaves the other hand inactive"), View.ActiveOff == EFFQuickSlot::None);
        return true;
    });
    Press(EKeys::Tab);
    Wait(TEXT("inspect active sword"), IsOpen);
    Capture(TEXT("InventoryActive"));
    Wait(TEXT("click Close"), [Down, Up](AFFRegionSession& Session)
    {
        Down(*Session.InventoryPanel, FVector2D(291., 39.));
        Up(*Session.InventoryPanel, FVector2D(291., 39.));
        return true;
    });
    Wait(TEXT("the Close button resumes gameplay"), IsClosed);
    Press(EKeys::R);
    Press(EKeys::Tab);
    Wait(TEXT("inspect drawn sword"), IsOpen);
    Wait(TEXT("draw preserves the main-hand assignment"), [this, IronSwordId](AFFRegionSession& Session)
    {
        const FFFEquipmentView View = Session.GetEquipmentView();
        TestTrue(TEXT("The drawn sword is still in slot 3"),
            View.bDrawn && View.Bindings[2] == IronSwordId && View.ActiveMain == EFFQuickSlot::Main3);
        return true;
    });
    Capture(TEXT("InventoryDrawn"));
    AddCommand(new FFunctionLatentCommand([Run]
    {
        if (AFFRegionSession* Session = Run->Session.Get(); Session && Session->IsEquipmentMenuOpen())
        {
            Session->SetEquipmentMenuOpen(false);
        }
        return true;
    }));

    return true;
}

#endif
