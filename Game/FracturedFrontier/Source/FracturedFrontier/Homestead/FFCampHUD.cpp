#include "Homestead/FFCampHUD.h"

#include "Combat/FFDuelArena.h"
#include "Components/CanvasPanel.h"
#include "Components/TextBlock.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFCampPiece.h"
#include "Homestead/FFHomesteadDirector.h"
#include "Player/FFPlayerState.h"

namespace
{
    const TCHAR* PieceNames[] = {TEXT("Foundation"), TEXT("Shelter"), TEXT("Storage chest"),
        TEXT("Campfire"), TEXT("Home anchor"), TEXT("Court anchor"), TEXT("Death cache")};

    void UpdateLabel(UTextBlock* Field, const FString& Value)
    {
        if (Field->GetText().ToString() != Value)
        {
            Field->SetText(FText::FromString(Value));
        }
    }
}

void UFFCampHUD::Display(const FString& Time, const FString& Title, const FString& Lines, const FString& Help)
{
    UpdateLabel(ClockText, Time);
    CampPanel->SetVisibility(Title.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    UpdateLabel(Heading, Title);
    UpdateLabel(Details, Lines);
    UpdateLabel(ActionText, Help);
}

FString AFFHomesteadDirector::GetHint(AActor* Target, EFFInteractionResult Result) const
{
    auto* Part = Cast<AFFCampPiece>(Target);
    if (!Part || Menu != EFFCampMenu::Closed) { return FString(); }
    const auto Kind = Part->GetKind();
    FString Name = PieceNames[static_cast<int32>(Kind)];
    if (Result != EFFInteractionResult::Success) { return Name + TEXT("   /   Move closer"); }
    if (Kind == EFFPiece::FieldAnchor && !Home.bFieldActive) { Name = TEXT("Activate court anchor"); }
    if (Kind == EFFPiece::Fire) { Name = Available(5) ? TEXT("Rest until morning") : TEXT("Rest until night"); }
    if (Kind == EFFPiece::Shelter) { Name = TEXT("Rest and recover"); }
    return TEXT("[ E ]   ") + Name;
}

FString AFFHomesteadDirector::Direction(FVector Destination) const
{
    const FVector Delta = Destination - Arena->Player->GetActorLocation();
    const double Angle = FMath::UnwindDegrees(Delta.Rotation().Yaw - Arena->PC->GetControlRotation().Yaw);
    const TCHAR* Bearing = FMath::Abs(Angle) < 20. ? TEXT("ahead") : FMath::Abs(Angle) > 150. ? TEXT("behind")
        : Angle > 0. ? TEXT("right") : TEXT("left");
    return FString::Printf(TEXT("%.0f m %s"), Delta.Size2D() / 100., Bearing);
}

FString AFFHomesteadDirector::Guide() const
{
    if (Menu == EFFCampMenu::Build) { return TEXT("Turn to aim. Enter builds on green ground."); }
    if (Menu == EFFCampMenu::Storage) { return TEXT("Store building materials here before dueling."); }
    if (Menu == EFFCampMenu::Travel) { return TEXT("Only carried items travel with you."); }
    if (Menu == EFFCampMenu::Routes) { return TEXT("Turn to line up a route. M closes routes."); }
    if (!Home.Caches.IsEmpty())
    {
        return TEXT("Death cache   /   ") + Direction(Home.Caches.Last().Location) + TEXT("     M   Routes");
    }
    const auto& Items = Arena->State->GetInventory();
    if (!Home.Has(EFFPiece::Foundation) && !Items.GetCount(EFFItem::Timber))
    {
        return TEXT("Gather timber and ore along the meadow trail.");
    }
    if (!Home.Has(EFFPiece::Anchor)) { return TEXT("H   Build your home on the meadow grass."); }
    if (!Home.bFieldActive) { return TEXT("Find the stone inside the gate. E activates it."); }
    return TEXT("E   Use an anchor     /     F   Duel in the ring");
}

void AFFHomesteadDirector::RefreshPanel()
{
    if (!HUD) { return; }
    const auto& Items = Arena->State->GetInventory();
    const int32 Minute = (360 + static_cast<int32>(Home.ClockSeconds * 6.)) % 1440;
    const FString Time = FString::Printf(TEXT("%s   %02d:%02d      /      Caches   %d"),
        Available(5) ? TEXT("NIGHT") : TEXT("DAY"), Minute / 60, Minute % 60, Home.Caches.Num());
    FString Title, Lines, Help;
    if (Menu == EFFCampMenu::Build)
    {
        Title = TEXT("BUILD     /     HOME");
        Lines = FString::Printf(TEXT("Timber   %d      Iron ore   %d\n\n"), Items.GetCount(EFFItem::Timber), Items.GetCount(EFFItem::Ore));
        for (int32 Index = 0; Index < Home.PieceCount; ++Index)
        {
            const auto Kind = static_cast<EFFPiece>(Index);
            Lines += FString::Printf(TEXT("%s [ %d ]   %s    /    %s\n"), Kind == Selected ? TEXT(">") : TEXT("  "),
                Index + 1, PieceNames[Index], Home.Has(Kind) ? TEXT("Built") : Index < 3 ? TEXT("1 timber") : TEXT("1 ore"));
        }
        FVector Point;
        const FText Error = Placement(Point);
        if (Home.Has(Selected))
        {
            if (IsValid(Preview)) { Preview->Destroy(); Preview = nullptr; }
            Help = Selected == EFFPiece::Anchor ? TEXT("Your home respawn is active.\nH   Close")
                : TEXT("Stand near the selected piece.\nBackspace   Dismantle     H   Close");
        }
        else
        {
            if (!Preview) { Preview = Spawn(Selected, Point, true); }
            if (Preview)
            {
                Preview->SetActorLocation(Point);
                Preview->Configure(Selected, true, Error.IsEmpty());
            }
            Help = Error.IsEmpty() ? TEXT("Ready to place.\nEnter   Build     H   Close") : Error.ToString() + TEXT("\n1-5   Select     H   Close");
        }
    }
    else if (Menu == EFFCampMenu::Storage)
    {
        Title = TEXT("HOME CHEST");
        Lines = TEXT("Material    /    Pack    /    Stored\n\n");
        for (int32 Index = 0; Index < 4; ++Index)
        {
            const auto Item = static_cast<EFFItem>(Index);
            Lines += FString::Printf(TEXT("%s [ %d ]   %s     /    %d    /    %d\n"), Index == Row ? TEXT(">") : TEXT("  "),
                Index + 1, Items.GetItem(Item).Name, Items.GetCount(Item), Home.GetStored(Item));
        }
        Lines += FString::Printf(TEXT("\nWeight   %d of %d"), Items.GetWeight(), Items.MaxWeight);
        Help = TEXT("1-4   Select      R   Store      V   Take\nEnter   Close");
    }
    else if (Menu == EFFCampMenu::Travel && Source.IsValid())
    {
        const bool bOutbound = Source->GetKind() == EFFPiece::Anchor;
        Title = TEXT("FRACTURE ANCHOR");
        Lines = bOutbound ? TEXT("Destination    /    Court") : TEXT("Destination    /    Home");
        if (Home.bFieldActive && Home.Has(EFFPiece::Anchor))
        {
            if (bOutbound && Home.Caches.ContainsByPredicate([](const auto& C) { return C.bHadFieldAnchor; }))
            {
                Lines += TEXT("\n\nNearest active anchor to your drop.\nFinish the journey on foot.");
            }
            Help = TEXT("Enter   Travel      M   Routes");
        }
        else
        {
            Help = bOutbound ? TEXT("Find and activate the court anchor.\nM   Routes") : TEXT("Build your home anchor first.\nM   Routes");
        }
    }
    else if (Menu == EFFCampMenu::Routes)
    {
        Title = TEXT("ROUTES     /     ASHEN VALE");
        Lines = TEXT("Meadow    /    ") + Direction(FVector(-3100, 0, 0));
        Lines += TEXT("\nCourt gate    /    ") + Direction(FVector(-1420, 0, 0));
        Lines += Home.Has(EFFPiece::Anchor) ? TEXT("\nHome anchor    /    ") + Direction(Home.GetLocation(EFFPiece::Anchor)) : TEXT("\nHome anchor    /    Unbuilt");
        Lines += Home.bFieldActive ? TEXT("\nCourt anchor    /    ") + Direction(GetActorLocation()) : TEXT("\nCourt anchor    /    Inactive");
        const int32 Last = Home.Caches.Num() - 1 - Row * 4;
        for (int32 I = Last; I >= FMath::Max(0, Last - 3); --I)
        {
            Lines += FString::Printf(TEXT("\nCache %d    /    %s"), I + 1, *Direction(Home.Caches[I].Location));
        }
        Help = Home.Caches.Num() > 4 ? TEXT("Z / X   Other caches\nM   Close") : TEXT("Use E at a stone to travel.\nM   Close");
    }
    HUD->Display(Time, Title, Lines, Help);
}
