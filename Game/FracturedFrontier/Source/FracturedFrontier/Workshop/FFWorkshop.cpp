#include "Workshop/FFWorkshop.h"

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelArena.h"
#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "GameFramework/PlayerController.h"
#include "Homestead/FFHomesteadDirector.h"
#include "Persistence/FFWorkshopSaveGame.h"
#include "Player/FFPlayerState.h"
#include "Workshop/FFWorkshopHUD.h"
#include "Workshop/FFWorkshopSite.h"

namespace
{
    constexpr int32 ForgeId = FFFInventory::NodeCount;
    constexpr int32 ChestId = ForgeId - 1;

    bool HasWon(const AFFPlayerState& State)
    {
        return State.GetProgression().GetClaimedVictoryId() == FFFProgression::DuelVictoryId();
    }
}

AFFWorkshop::AFFWorkshop()
{
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Workshop")));
}

void AFFWorkshop::Initialize(AFFDuelArena& Duel)
{
    Arena = &Duel;
    Character = CastChecked<AFracturedFrontierCharacter>(Arena->Player.Get());
    Character->OnInteractionResult.AddUObject(this, &ThisClass::InteractionFeedback);
    Sites.SetNum(ForgeId + 1);
    for (TActorIterator<AFFWorkshopSite> It(GetWorld()); It; ++It)
    {
        if (ensure(Sites.IsValidIndex(It->SiteId) && !Sites[It->SiteId]))
        {
            Sites[It->SiteId] = *It;
            It->OnUse.BindUObject(this, &ThisClass::UseSite);
        }
    }
    RefreshSites();
    for (const FKey& Key : {EKeys::I, EKeys::G, EKeys::B, EKeys::T, EKeys::Z, EKeys::X,
        EKeys::R, EKeys::V, EKeys::J, EKeys::O})
    {
        Arena->InputComponent->BindKey(Key, IE_Released, Arena.Get(), &AFFDuelArena::QueueMenuKey);
    }
    HUD = CreateWidget<UFFWorkshopHUD>(Arena->PC.Get(), WorkshopHUDClass);
    if (ensure(HUD))
    {
        HUD->AddToViewport(1);
    }

    if (!Arena->Homestead && (UFFWorkshopSaveGame::Exists(false, Arena->Slot) || UFFWorkshopSaveGame::Exists(true, Arena->Slot)))
    {
        Arena->Notify(TEXT("Continue with L or load a recovery copy with O."));
        Arena->FeedbackTime = 12.f;
    }
}

void AFFWorkshop::EndPlay(const EEndPlayReason::Type Reason)
{
    if (IsValid(Character))
    {
        Character->OnInteractionResult.RemoveAll(this);
    }
    for (AFFWorkshopSite* Site : Sites)
    {
        if (IsValid(Site))
        {
            Site->OnUse.Unbind();
        }
    }
    if (HUD)
    {
        HUD->RemoveFromParent();
    }
    Super::EndPlay(Reason);
}

void AFFWorkshop::RefreshSites()
{
    const auto& State = *Arena->State.Get();
    for (AFFWorkshopSite* Site : Sites)
    {
        if (IsValid(Site))
        {
            Site->SetTargetable(Arena->Round != EFFDuelState::Fighting);
        }
    }
    for (int32 Node = 0; Node < ForgeId; ++Node)
    {
        if (ensure(IsValid(Sites[Node])))
        {
            Sites[Node]->SetAvailable(!State.GetInventory().IsClaimed(Node) && (Node != ChestId || HasWon(State))
                && (!Arena->Homestead || Arena->Homestead->Available(Node)));
        }
    }
}

bool AFFWorkshop::CanUsePack() const
{
    return IsValid(Arena) && Arena->State.IsValid() && Arena->State->HasAuthority()
        && IsValid(Character) && Arena->PlayerCombat->IsAlive() && Arena->Round != EFFDuelState::Fighting;
}

bool AFFWorkshop::InReach(const AFFWorkshopSite& Site) const
{
    // Recheck from the pawn even with the menu open. The camera can see around obstacles.
    const FVector Start = Character->GetActorLocation();
    const FVector End = Site.GetActorLocation() + FVector(0, 0, 85);
    FHitResult Hit;
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(FFWorkshopReach), false, Character);
    return GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params)
        && Hit.GetActor() == &Site && FVector::DistSquared(Start, Hit.ImpactPoint) <= FMath::Square(Character->GetInteractionRange());
}

EFFInteractionResult AFFWorkshop::UseSite(AFFPlayerState& Player, AFFWorkshopSite& Site)
{
    const int32 Id = Site.SiteId;
    if (!CanUsePack() || &Player != Arena->State.Get() || !Sites.IsValidIndex(Id) || Sites[Id] != &Site)
    {
        Arena->Notify(TEXT("Use the workshop between bouts."));
        return EFFInteractionResult::InvalidState;
    }
    if (!InReach(Site))
    {
        return EFFInteractionResult::OutOfRange;
    }
    if (Arena->Homestead)
    {
        Arena->Homestead->CloseMenu();
        if (!Arena->Homestead->Available(Id))
        {
            Arena->Notify(TEXT("Moon herbs bloom at night. Rest by a fire."));
            return EFFInteractionResult::InvalidState;
        }
    }
    if (Id == ForgeId)
    {
        Arena->bShowSkills = false;
        bPackOpen = bAtForge = bRefreshPack = true;
        Arena->Notify(TEXT("Use 1-4 to craft. Press I to leave the forge."));
        return EFFInteractionResult::Success;
    }
    if (Id == ChestId && !HasWon(Player))
    {
        Arena->Notify(TEXT("Defeat the Ash Warden to unlock the chest."));
        return EFFInteractionResult::InvalidState;
    }
    FFFInventory& Items = Player.EditInventory();
    const bool bKnewSword = Items.IsKnown(EFFRecipe::Forge);
    const bool bKnewTonic = Items.IsKnown(EFFRecipe::Brew);
    const FText Error = Items.TryGather(Id, Items.GetRevision());
    if (!Error.IsEmpty())
    {
        Arena->Notify(Error.ToString());
        return Items.IsClaimed(Id) ? EFFInteractionResult::AlreadyActivated : EFFInteractionResult::InvalidState;
    }
    RefreshSites();
    bRefreshPack = true;
    const EFFItem Item = Items.GetYieldItem(Id);
    FString Message = FString::Printf(TEXT("+%d  %s"), Items.GetYieldCount(Id), Items.GetItem(Item).Name);
    if (!bKnewSword && Items.IsKnown(EFFRecipe::Forge))
    {
        Message += TEXT("    /    Iron sword recipe discovered");
    }
    else if (!bKnewTonic && Items.IsKnown(EFFRecipe::Brew))
    {
        Message += TEXT("    /    Tonic recipe discovered");
    }
    else if (Id == ChestId && Items.IsKnown(EFFRecipe::Temper))
    {
        Message += TEXT("    /    Tempering discovered");
    }
    Arena->Notify(Message);
    return EFFInteractionResult::Success;
}

void AFFWorkshop::InteractionFeedback(EFFInteractionResult Result)
{
    if (Result == EFFInteractionResult::NoTarget || Result == EFFInteractionResult::InvalidTarget)
    {
        Arena->Notify(Arena->Homestead ? TEXT("Aim at a nearby object to interact.")
            : TEXT("Center the crosshair on a resource or the forge."));
    }
    else if (Result == EFFInteractionResult::OutOfRange || Result == EFFInteractionResult::Obstructed)
    {
        Arena->Notify(TEXT("Move closer with a clear path to the target."));
    }
}

FString AFFWorkshop::GetGuide() const
{
    const auto& Items = Arena->State->GetInventory();
    if (bPackOpen)
    {
        return bAtForge ? TEXT("Recipes use materials from your pack.") : TEXT("Use E at the forge to craft or store items.");
    }
    if (Arena->Homestead)
    {
        return Arena->Homestead->Guide();
    }
    if (!Items.IsKnown(EFFRecipe::Forge)) { return TEXT("Aim at ore and timber. Press E to gather."); }
    if (!Items.GetQuality()) { return TEXT("Use E at the glowing forge to make a sword."); }
    if (!Items.IsEquipped()) { return TEXT("G equips the iron sword from your pack."); }
    if (!Items.GetDurability()) { return TEXT("Return to the forge to repair your sword."); }
    if (!HasWon(*Arena->State.Get())) { return TEXT("Press F to challenge the Ash Warden."); }
    if (!Items.IsClaimed(ChestId)) { return TEXT("Use E on the chest beside the forge."); }
    if (Items.GetQuality() == 1 && !Arena->State->GetProgression().IsSmithingUnlocked()
        && Arena->State->GetProgression().GetAvailablePoints() > 0)
    {
        return TEXT("Open your pack with I. Press B for Smithing.");
    }
    if (Items.GetQuality() == 1 && Arena->State->GetProgression().IsSmithingUnlocked())
    {
        return TEXT("Temper your sword at the forge with 2.");
    }
    return TEXT("F   Rematch      /      I   Check your gear");
}

FString AFFWorkshop::GetAimHint() const
{
    AActor* Target = nullptr;
    const auto Result = Character->FindInteractionTarget(Target);
    const auto* Site = Cast<AFFWorkshopSite>(Target);
    if (!Site)
    {
        return Arena->Homestead ? Arena->Homestead->GetHint(Target, Result) : FString();
    }
    const int32 Id = Site->SiteId;
    const auto& Items = Arena->State->GetInventory();
    const FString Name = Id == ForgeId ? TEXT("Forge & stash") : Id == ChestId ? TEXT("Warden chest")
        : Items.GetItem(Items.GetYieldItem(Id)).Name;
    if (Items.IsClaimed(Id)) { return Name + TEXT("   /   Empty"); }
    if (Arena->Homestead && !Arena->Homestead->Available(Id)) { return TEXT("Moon herbs   /   Night only"); }
    if (Id == ChestId && !HasWon(*Arena->State.Get())) { return Name + TEXT("   /   Win a duel first"); }
    return Result == EFFInteractionResult::Success ? TEXT("[ E ]   ") + Name : Name + TEXT("   /   Move closer");
}

void AFFWorkshop::ClosePack()
{
    bPackOpen = bAtForge = false;
    HintDelay = 0.f;
    if (HUD)
    {
        HUD->ShowPack(false);
    }
}

void AFFWorkshop::Update(float DeltaSeconds)
{
    if (TonicRemaining > 0.f)
    {
        TonicRemaining = FMath::Max(0.f, TonicRemaining - DeltaSeconds);
        if (TonicRemaining == 0.f)
        {
            Arena->RefreshBonuses();
            Arena->Notify(TEXT("Stamina tonic wore off."));
        }
    }
    HintDelay -= DeltaSeconds;
    if (HintDelay > 0.f && !bRefreshPack)
    {
        return;
    }
    HintDelay = .1f;
    if (bAtForge && (!IsValid(Sites[ForgeId]) || !InReach(*Sites[ForgeId])))
    {
        ClosePack();
        Arena->Notify(TEXT("Return to the forge to craft or store items."));
    }
    if (HUD)
    {
        const auto& Items = Arena->State->GetInventory();
        const bool bAim = !bPackOpen && !Arena->bShowSkills && CanUsePack();
        HUD->UpdateHint(bAim ? GetAimHint() : FString(), bAim, Items, TonicRemaining);
        if (bRefreshPack && bPackOpen)
        {
            HUD->ShowPack(true);
            HUD->UpdatePack(Items, Arena->State->GetProgression(), bAtForge, SelectedRow);
        }
    }
    bRefreshPack = false;
}

bool AFFWorkshop::HandleKey(FKey Key, int32 RecipeIndex)
{
    if (RecipeIndex != INDEX_NONE && !bPackOpen)
    {
        return false;
    }
    if (!CanUsePack())
    {
        Arena->Notify(TEXT("Use your pack between bouts."));
        return true;
    }
    if (Key == EKeys::I)
    {
        Arena->bShowSkills = false;
        if (bPackOpen) { ClosePack(); }
        else { bPackOpen = bRefreshPack = true; }
        return true;
    }

    auto& Player = *Arena->State.Get();
    auto& Items = Player.EditInventory();
    bRefreshPack = true;
    if (Key == EKeys::G)
    {
        const FText Error = Items.TryEquip(Items.GetRevision());
        Arena->Notify(!Error.IsEmpty() ? Error.ToString() : Items.IsEquipped()
            ? TEXT("Iron sword equipped.") : TEXT("Training sword equipped."));
        Arena->RefreshBonuses();
    }
    else if (Key == EKeys::T)
    {
        if (TonicRemaining > 0.f)
        {
            Arena->Notify(TEXT("Tonic already active."));
            return true;
        }
        const FText Error = Items.TryDrink(Items.GetRevision());
        if (Error.IsEmpty())
        {
            TonicRemaining = 60.f;
            Arena->RefreshBonuses();
            Arena->Notify(TEXT("+30 maximum stamina for 60 seconds."));
        }
        else { Arena->Notify(Error.ToString()); }
    }
    else if (!bPackOpen)
    {
        return true;
    }
    else if (Key == EKeys::B)
    {
        const auto Result = Player.TryUnlockSmithing();
        Arena->Notify(Result == EFFSpecialtyUnlockResult::MissingPrerequisite ? TEXT("Craft an item first.")
            : Result == EFFSpecialtyUnlockResult::Unlocked ? TEXT("Smithing learned. You can temper swords.")
            : FFFProgression::GetUnlockResultText(Result).ToString());
    }
    else if (Key == EKeys::Z || Key == EKeys::X)
    {
        constexpr int32 Rows = static_cast<int32>(EFFItem::Count);
        SelectedRow = (SelectedRow + (Key == EKeys::Z ? Rows - 1 : 1)) % Rows;
    }
    else if (!bAtForge || !IsValid(Sites[ForgeId]) || !InReach(*Sites[ForgeId]))
    {
        Arena->Notify(TEXT("Use E at the forge to craft or transfer items."));
    }
    else if (Key == EKeys::R || Key == EKeys::V)
    {
        const FText Error = Items.TryTransfer(static_cast<EFFItem>(SelectedRow), 1, Key == EKeys::R, Items.GetRevision());
        Arena->Notify(!Error.IsEmpty() ? Error.ToString() : Key == EKeys::R ? TEXT("Stored one item.") : TEXT("Retrieved one item."));
    }
    else if (RecipeIndex != INDEX_NONE)
    {
        Craft(RecipeIndex);
    }
    return true;
}

void AFFWorkshop::Craft(int32 RecipeIndex)
{
    auto& Player = *Arena->State.Get();
    auto& Items = Player.EditInventory();
    const auto Recipe = static_cast<EFFRecipe>(RecipeIndex);
    const FText Error = Items.TryCraft(Recipe, Player.GetProgression().IsSmithingUnlocked(), Items.GetRevision());
    if (!Error.IsEmpty())
    {
        Arena->Notify(Error.ToString());
        return;
    }
    Arena->RefreshBonuses();
    const bool bFirst = Player.TryClaimCraftAward();
    const FString Message = Recipe == EFFRecipe::Forge ? TEXT("Sword made. G to equip.")
        : Recipe == EFFRecipe::Temper ? TEXT("Sword tempered. +10 damage.")
        : Recipe == EFFRecipe::Brew ? TEXT("Tonic brewed. T to drink.") : TEXT("Sword repaired.");
    Arena->Notify(bFirst ? Message + TEXT("  +50 XP, +1 point") : Message);
}

void AFFWorkshop::Save(bool bRecovery)
{
    const auto Result = UFFWorkshopSaveGame::Save(*Arena->State.Get(), Arena->PlayerCombat->GetHealth(),
        Arena->BaseHealth, TonicRemaining, bRecovery, Arena->Slot);
    if (Result == EFFWorkshopSaveResult::Success)
    {
        Arena->Notify(bRecovery ? TEXT("Recovery copy saved.") : TEXT("Workshop progress saved."));
    }
    else if (Result == EFFWorkshopSaveResult::WriteFailed)
    {
        Arena->Notify(TEXT("Save could not be verified. Check free space."));
    }
    else
    {
        Arena->Notify(bRecovery ? TEXT("Copy protected. Try O to load it.") : TEXT("Save protected. L to load or J to save a copy."));
    }
}

void AFFWorkshop::Load(bool bRecovery)
{
    float Health = 0.f;
    float Remaining = 0.f;
    const auto Result = UFFWorkshopSaveGame::Load(*Arena->State.Get(), Arena->BaseHealth, Health, Remaining, bRecovery, Arena->Slot);
    if (!UFFWorkshopSaveGame::DidLoad(Result))
    {
        Arena->Notify(Result == EFFWorkshopSaveResult::Missing ? TEXT("No save in this slot.")
            : TEXT("No valid save. Current progress unchanged."));
        return;
    }
    TonicRemaining = Remaining;
    Arena->ResetArena(Health);
    RefreshSites();
    Arena->Notify(Result == EFFWorkshopSaveResult::Recovered ? TEXT("Damaged save. Restored the last good copy.")
        : Result == EFFWorkshopSaveResult::Protected ? (bRecovery ? TEXT("Loaded read-only recovery copy.") : TEXT("Loaded read-only. J saves a recovery copy."))
        : bRecovery ? TEXT("Recovery copy loaded.") : TEXT("Workshop progress loaded."));
}
