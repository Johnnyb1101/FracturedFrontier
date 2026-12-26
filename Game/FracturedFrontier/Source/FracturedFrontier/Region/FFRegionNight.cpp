#include "Region/FFRegionSession.h"

#include "Camera/CameraComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "EngineUtils.h"
#include "FracturedFrontierCharacter.h"
#include "Homestead/FFCampPiece.h"
#include "Player/FFPlayerState.h"
#include "Region/FFMineEncounter.h"
#include "Region/FFRegionCamp.h"
#include "Region/FFRegionHUD.h"
#include "Region/FFRegionTablet.h"
#include "Workshop/FFWorkshopSite.h"

namespace
{
    constexpr double Cycle = 240.;

    FString Remaining(float Seconds)
    {
        const int32 Time = FMath::CeilToInt(Seconds);
        return FString::Printf(TEXT("%d:%02d"), Time / 60, Time % 60);
    }
}

bool AFFRegionSession::IsNight() const
{
    return Camp->Home.ClockSeconds >= Cycle / 2.;
}

void AFFRegionSession::InitializeDay()
{
    for (TActorIterator<ADirectionalLight> It(GetWorld()); It; ++It)
    {
        Sun = It->FindComponentByClass<UDirectionalLightComponent>();
        break;
    }
    for (TActorIterator<AFFRegionTablet> It(GetWorld()); It; ++It)
    {
        Tablet = *It;
        Tablet->OnUse.BindUObject(this, &ThisClass::UseTablet);
        break;
    }
    RefreshSites();
    UpdateLighting();
}

void AFFRegionSession::UpdateTime(float DeltaSeconds)
{
    const bool bNight = IsNight();
    const bool bVigor = VigorSeconds > 0.f;
    const bool bTonic = TonicSeconds > 0.f;
    VigorSeconds = FMath::Max(0.f, VigorSeconds - DeltaSeconds);
    TonicSeconds = FMath::Max(0.f, TonicSeconds - DeltaSeconds);
    if (bVigor != (VigorSeconds > 0.f) || bTonic != (TonicSeconds > 0.f))
    {
        UpdatePreparation();
    }
    Camp->Home.ClockSeconds = FMath::Fmod(Camp->Home.ClockSeconds + DeltaSeconds, Cycle);
    if (bNight != IsNight()) { RefreshSites(); }
    if (RefreshTime <= DeltaSeconds) { UpdateLighting(); }
}

void AFFRegionSession::RefreshSites()
{
    const auto& Items = State->GetInventory();
    for (AFFWorkshopSite* Site : Sites)
    {
        if (IsValid(Site) && Site != Forge)
        {
            Site->SetAvailable(!Items.IsClaimed(Site->SiteId) && (Site->SiteId != MoonHerbId || IsNight()));
        }
    }
    RefreshTime = 0.f;
}

void AFFRegionSession::UpdateLighting()
{
    if (!Sun.IsValid()) { return; }
    const float Phase = static_cast<float>(Camp->Home.ClockSeconds / Cycle);
    const float Daylight = FMath::Clamp(.5f + 2.f * FMath::Sin(Phase * TWO_PI), 0.f, 1.f);
    if (Daylight == LastDaylight) { return; }
    LastDaylight = Daylight;
    Sun->SetIntensity(FMath::Lerp(1.15f, 8.f, Daylight));
    Sun->SetLightColor(FMath::Lerp(FLinearColor(.2f, .36f, .94f), FLinearColor(1.f, .78f, .56f), Daylight));
    auto& Exposure = Player->GetFollowCamera()->PostProcessSettings;
    Exposure.bOverride_AutoExposureBias = true;
    Exposure.AutoExposureBias = FMath::Lerp(-2.15f, 1.f, Daylight);
}

void AFFRegionSession::WaitAtFire()
{
    AActor* Target = nullptr;
    Player->FindInteractionTarget(Target);
    const auto* Piece = Cast<AFFCampPiece>(Target);
    if (!Piece || Piece->GetKind() != EFFPiece::Fire || !Camp->InReach(*Piece))
    {
        Notify(TEXT("Face your campfire to wait"));
        return;
    }
    CloseMenu();
    // Waiting moves the sun only. Timed effects use actual play time.
    Camp->Home.ClockSeconds = IsNight() ? 12. : Cycle / 2. + 12.;
    RefreshSites();
    UpdateLighting();
    Notify(IsNight() ? TEXT("Nightfall   /   Look for moon herbs by the covered path") : TEXT("Daybreak"));
    LogState(TEXT("Waited"));
}

EFFInteractionResult AFFRegionSession::UseTablet(AFFPlayerState& User, AFFRegionTablet& Stone)
{
    if (!bReady || JourneySuspended() || BossScene || bBellPending || Mine->IsBusy()
        || RockfallTime > 0.f || TransitionFrame == GFrameCounter
        || &User != State.Get() || !User.HasAuthority() || !Player.IsValid() || Tablet.Get() != &Stone)
    {
        return EFFInteractionResult::InvalidState;
    }
    if (!InReach(Stone)) { return EFFInteractionResult::OutOfRange; }
    CloseMenu();
    if (!Progress.bReadText && TonicSeconds > 0.f) { TonicSeconds += 30.f; }
    Progress.bReadText = true;
    Notify(TEXT("Moonflower inscription   /   Your stamina tonic lasts 90 seconds"));
    LogState(TEXT("Read tablet"));
    return EFFInteractionResult::Success;
}

void AFFRegionSession::DrinkTonic()
{
    if (TonicSeconds > 0.f)
    {
        Notify(TEXT("Stamina tonic already active"));
        return;
    }
    auto& Items = State->EditInventory();
    if (const auto Error = Items.TryDrink(Items.GetRevision()); !Error.IsEmpty())
    {
        Notify(Error.ToString());
        return;
    }
    TonicSeconds = Progress.bReadText ? 90.f : 60.f;
    UpdatePreparation();
    Notify(TEXT("Stamina tonic   /   +30 maximum stamina"));
    LogState(TEXT("Drank tonic"));
}

void AFFRegionSession::UpdatePreparation()
{
    Mine->SetPreparation(Progress.ExtraStamina(VigorSeconds > 0.f, TonicSeconds > 0.f),
        Progress.MaxHealth() - 100.f, VigorSeconds > 0.f);
    RefreshTime = 0.f;
}

void AFFRegionSession::NotifyAward(const FString& Message, uint16 Award, bool bCheckpoint)
{
    // Called only when a permanent milestone first succeeds. Imports never replay rewards.
    if (VigorSeconds > 0.f) { Progress.RestedAwards |= Award; }
    const FString Result = FString::Printf(TEXT("%s   /   +%.1f XP"), *Message, Progress.XPTenths(Award) / 10.);
    if (bCheckpoint) { Checkpoint(Result); }
    else { Notify(Result); }
}

void AFFRegionSession::LearnSpecialty(FKey Key)
{
    if (Key != EKeys::One && Key != EKeys::Two && Key != EKeys::Three)
    {
        Notify(TEXT("Close specialties with P first"));
        return;
    }
    const auto Choice = Key == EKeys::One ? FFFRegionProgress::Reserve
        : Key == EKeys::Two ? FFFRegionProgress::Resolve : FFFRegionProgress::Smithing;
    const uint16 Awards = Progress.Awards(State->GetInventory(), Camp->Home);
    const FString Error = Progress.Unlock(Choice, Awards);
    if (!Error.IsEmpty())
    {
        Notify(Error);
        return;
    }
    UpdatePreparation();
    if (Choice == FFFRegionProgress::Resolve) { Mine->Reset(Mine->Health() + 15.f); }
    Notify(Choice == FFFRegionProgress::Reserve ? TEXT("Reserve   /   +10 maximum stamina")
        : Choice == FFFRegionProgress::Resolve ? TEXT("Resolve   /   +15 maximum health")
        : TEXT("Smithing   /   Temper your equipped sword at the home forge"));
    LogState(TEXT("Learned specialty"));
}

void AFFRegionSession::DescribeProgress(FFFRegionView& View) const
{
    const auto& Items = State->GetInventory();
    const uint16 Awards = Progress.Awards(Items, Camp->Home);
    const int32 Points = Progress.AvailablePoints(Awards);
    View.Experience = FString::Printf(TEXT("%.1f XP   (%.1f rested)     [ P ]   Specialties   %d"),
        Progress.XPTenths(Awards) / 10., FFFRegionProgress::BaseXP(Progress.RestedAwards) / 10., Points);
    View.Effects = IsNight() ? TEXT("Night") : TEXT("Day");
    if (VigorSeconds > 0.f) { View.Effects += TEXT("    /    Hearth's Vigor ") + Remaining(VigorSeconds); }
    if (TonicSeconds > 0.f) { View.Effects += TEXT("    /    Tonic ") + Remaining(TonicSeconds); }
    View.Supplies = FString::Printf(TEXT("Moon herbs   %d      [ T ]   Stamina tonic   %d"),
        Items.GetCount(EFFItem::Herb), Items.GetCount(EFFItem::Tonic));
    if (!bSpecialties) { return; }

    View.Title = FString::Printf(TEXT("SPECIALTIES   /   %d to spend"), Points);
    View.Actions = FString::Printf(TEXT("%s    Reserve      +10 stamina\n%s    Resolve       +15 health\n%s    Smithing     Temper a sword"),
        (Progress.Choices & FFFRegionProgress::Reserve) ? TEXT("Known") : TEXT("[  1  ]"),
        (Progress.Choices & FFFRegionProgress::Resolve) ? TEXT("Known") : TEXT("[  2  ]"),
        Progress.HasSmithing() ? TEXT("Known") : TEXT("[  3  ]"));
    View.Detail = TEXT("Earn a point at 50 and 100 XP. Resolve requires Reserve. Choices are permanent.");
    View.Footer = Progress.bBellSeal ? TEXT("Bell Seal   /   Regional artifact         [ P ]   Close") : TEXT("[ P ]   Close");
}
