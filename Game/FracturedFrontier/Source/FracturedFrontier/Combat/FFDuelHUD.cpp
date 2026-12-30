#include "Combat/FFDuelHUD.h"

#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelArena.h"
#include "Components/CanvasPanel.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Progression/FFProgression.h"

namespace
{
    void Label(UTextBlock* Field, const FString& Value)
    {
        if (Field->GetText().ToString() != Value)
        {
            Field->SetText(FText::FromString(Value));
        }
    }

    FString EnemyCue(const UFFCombatComponent& Enemy)
    {
        switch (Enemy.GetPhase())
        {
        case EFFCombatPhase::Windup: return Enemy.IsHeavyAttack() ? TEXT("HEAVY STRIKE") : TEXT("QUICK STRIKE");
        case EFFCombatPhase::Active: return TEXT("STRIKING");
        case EFFCombatPhase::Recovery: return TEXT("RECOVERING");
        case EFFCombatPhase::Stagger: return TEXT("STAGGERED");
        default: return TEXT("APPROACHING");
        }
    }

    FString SkillLine(const FFFProgression& Progress, const FFFSpecialtyNode& Node, int32 Number)
    {
        FString Status;
        if (Progress.IsSpecialtyUnlocked(Node.Id))
        {
            Status = TEXT("Learned");
        }
        else if (!Node.PrerequisiteId.IsNone() && !Progress.IsSpecialtyUnlocked(Node.PrerequisiteId))
        {
            const auto Nodes = FFFProgression::GetSpecialtyNodes();
            const int32 Parent = Nodes.IndexOfByPredicate([&](const auto& N) { return N.Id == Node.PrerequisiteId; });
            Status = FString::Printf(TEXT("Requires [%d]"), Parent + 1);
        }
        else
        {
            Status = Progress.GetAvailablePoints() >= Node.Cost
                ? FString::Printf(TEXT("Cost %d"), Node.Cost) : TEXT("No points");
        }
        return FString::Printf(TEXT("[%d]   %s     /     %s\n        %s"), Number, *Node.Name.ToString(), *Status, *Node.Description.ToString());
    }
}

void UFFDuelHUD::Refresh(EFFDuelState Round, const UFFCombatComponent& Player, const UFFCombatComponent& Enemy,
    const FFFProgression& Progress, bool bShowSkills, const FString& Feedback, bool bWorkshop, bool bHome)
{
    const bool bFighting = Round == EFFDuelState::Fighting;
    const bool bWindup = bFighting && Enemy.GetPhase() == EFFCombatPhase::Windup;
    Health->SetPercent(Player.GetHealth() / Player.GetMaxHealth());
    Stamina->SetPercent(Player.GetStamina() / Player.GetMaxStamina());
    OpponentHealth->SetPercent(Enemy.GetHealth() / Enemy.GetMaxHealth());
    Windup->SetPercent(bWindup ? Enemy.GetPhaseProgress() : 0.f);

    Label(Vitals, FString::Printf(TEXT("HEALTH   %.0f / %.0f         STAMINA   %.0f / %.0f"),
        Player.GetHealth(), Player.GetMaxHealth(), Player.GetStamina(), Player.GetMaxStamina()));
    Label(Mastery, FString::Printf(TEXT("Sword  %d     Defense  %d     XP  %d     Points  %d"),
        Progress.GetSwordProficiency(), Progress.GetDefenseProficiency(), Progress.GetExperience(), Progress.GetAvailablePoints()));
    Label(Opponent, FString::Printf(TEXT("ASH WARDEN     /     %.0f HP"), Enemy.GetHealth()));
    Label(Intent, bFighting ? EnemyCue(Enemy) : Round == EFFDuelState::Won ? TEXT("DEFEATED") : TEXT("WAITING"));

    FString Title, Action;
    switch (Round)
    {
    case EFFDuelState::Ready:
        Title = TEXT("THE BRASS COURT");
        Action = TEXT("[ E ]   Begin sword duel");
        break;
    case EFFDuelState::Won:
        Title = TEXT("VICTORY");
        Action = TEXT("[ E ]   Rematch");
        break;
    case EFFDuelState::Lost:
        Title = TEXT("DEFEAT");
        Action = TEXT("[ E ]   Respawn");
        break;
    case EFFDuelState::Fighting:
        Title = Player.IsParrying() ? TEXT("PARRY") : Player.IsGuarding() ? TEXT("GUARD")
            : Player.IsDodging() ? TEXT("ROLL") : Player.GetPhase() == EFFCombatPhase::Stagger ? TEXT("STAGGERED")
            : Player.GetPhase() == EFFCombatPhase::Recovery ? TEXT("RECOVERING")
            : Player.IsAttacking() ? (Player.IsHeavyAttack() ? TEXT("HEAVY STRIKE") : TEXT("LIGHT STRIKE"))
            : TEXT("DUEL");
        Action = bWindup ? TEXT("Watch the gold bar. Parry as it fills.") : TEXT("Close the distance and strike.");
        break;
    }
    if (bWorkshop && !bFighting)
    {
        Title = Round == EFFDuelState::Ready ? TEXT("THE IRON COURT") : Title;
        Action = Round == EFFDuelState::Lost ? TEXT("[ F ]   Respawn")
            : bShowSkills ? TEXT("[ P ]   Close specialties") : TEXT("Aim at a resource or the forge and press E");
        if (bShowSkills && Progress.HasCraftAward() && !Progress.IsSmithingUnlocked()
            && Progress.GetAvailablePoints() == 1 && !Progress.GetClaimedVictoryId().IsNone())
        {
            Action = TEXT("Last point. Save it for Smithing in your pack?");
        }
    }
    if (bHome && Round == EFFDuelState::Ready)
    {
        Title = TEXT("ASHEN VALE");
    }
    Label(Banner, Title);
    Label(Prompt, Feedback.IsEmpty() ? Action : Feedback);
    Label(Hint, bFighting ? TEXT("LMB   Light      MMB   Heavy      RMB   Guard / parry      RMB + Space   Roll      WASD   Move")
        : bHome ? TEXT("E   Use     H   Build     M   Routes     I   Pack     F   Duel     P   Skills     K / L   Save / load")
        : bWorkshop ? TEXT("E   Interact      I   Pack      F   Duel / respawn      P   Skills      K   Save      L   Load")
        : TEXT("E   Duel / respawn      P   Skills      K   Save      L   Load"));
    Skills->SetVisibility(bShowSkills ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    if (bShowSkills)
    {
        Label(Points, FString::Printf(TEXT("SPECIALTIES      /      %d POINTS LEFT"), Progress.GetAvailablePoints()));
        UTextBlock* Lines[] = {Node1, Node2, Node3, Node4};
        const auto Nodes = FFFProgression::GetSpecialtyNodes();
        if (ensure(Nodes.Num() == UE_ARRAY_COUNT(Lines)))
        {
            for (int32 I = 0; I < Nodes.Num(); ++I)
            {
                Label(Lines[I], SkillLine(Progress, Nodes[I], I + 1));
            }
        }
    }
}
