#include "Progression/FFProgression.h"

#define LOCTEXT_NAMESPACE "FFProgression"

namespace
{
    constexpr int32 DuelVictoryExperience = 100;
    constexpr int32 EarlyProficiencyLimit = 8;
    constexpr int32 ProficiencyPerRank = 4;
    constexpr int32 EarlyProficiencyGain = 2;
    constexpr int32 LateProficiencyGain = 1;

    const FFFSpecialtyNode* FindSpecialty(FName NodeId)
    {
        for (const FFFSpecialtyNode& Node : FFFProgression::GetSpecialtyNodes())
        {
            if (Node.Id == NodeId)
            {
                return &Node;
            }
        }

        return nullptr;
    }

    bool AdvanceProficiency(int32& Value)
    {
        if (Value >= FFFProgression::MaxProficiency)
        {
            return false;
        }

        const int32 Gain = Value < EarlyProficiencyLimit ? EarlyProficiencyGain : LateProficiencyGain;
        Value = FMath::Min(Value + Gain, FFFProgression::MaxProficiency);
        return true;
    }

    bool IsValidProficiency(int32 Value)
    {
        return Value >= 0 && Value <= FFFProgression::MaxProficiency
            && (Value >= EarlyProficiencyLimit || Value % EarlyProficiencyGain == 0);
    }
}

FName FFFProgression::DuelVictoryId()
{
    static const FName Id(TEXT("Encounter.TrainingDuel.Victory"));
    return Id;
}

TConstArrayView<FFFSpecialtyNode> FFFProgression::GetSpecialtyNodes()
{
    static const FName SwordDisciplineId(TEXT("Specialty.Sword.Discipline"));
    static const FName ReserveId(TEXT("Specialty.Conditioning.Reserve"));
    static const FFFSpecialtyNode Nodes[] = {
        {SwordDisciplineId, LOCTEXT("SwordDisciplineName", "Sword Discipline"),
            LOCTEXT("SwordDisciplineDescription", "+4 sword damage"), 1, NAME_None, {4.0f, 0.0f, 0.0f}},
        {FName(TEXT("Specialty.Sword.FollowThrough")), LOCTEXT("FollowThroughName", "Follow Through"),
            LOCTEXT("FollowThroughDescription", "+6 sword damage"), 1, SwordDisciplineId, {6.0f, 0.0f, 0.0f}},
        {ReserveId, LOCTEXT("ReserveName", "Reserve"),
            LOCTEXT("ReserveDescription", "+10 maximum stamina"), 1, NAME_None, {0.0f, 10.0f, 0.0f}},
        {FName(TEXT("Specialty.Conditioning.Resolve")), LOCTEXT("ResolveName", "Resolve"),
            LOCTEXT("ResolveDescription", "+15 maximum health"), 1, ReserveId, {0.0f, 0.0f, 15.0f}},
    };

    return MakeArrayView(Nodes);
}

FText FFFProgression::GetUnlockResultText(EFFSpecialtyUnlockResult Result)
{
    switch (Result)
    {
    case EFFSpecialtyUnlockResult::Unlocked:
        return LOCTEXT("SpecialtyAvailable", "Available");
    case EFFSpecialtyUnlockResult::AlreadyUnlocked:
        return LOCTEXT("SpecialtyUnlocked", "Unlocked");
    case EFFSpecialtyUnlockResult::UnknownNode:
        return LOCTEXT("UnknownSpecialty", "Unknown specialty");
    case EFFSpecialtyUnlockResult::MissingPrerequisite:
        return LOCTEXT("MissingSpecialtyPrerequisite", "Requires a prior specialty");
    case EFFSpecialtyUnlockResult::InsufficientPoints:
        return LOCTEXT("InsufficientSpecialtyPoints", "Needs more skill points");
    case EFFSpecialtyUnlockResult::NotAuthorized:
        return LOCTEXT("SpecialtyNotAuthorized", "Specialty unavailable");
    }

    return FText::GetEmpty();
}

bool FFFProgression::RecordSwordHit()
{
    return AdvanceProficiency(SwordProficiency);
}

bool FFFProgression::RecordEffectiveDefense()
{
    return AdvanceProficiency(DefenseProficiency);
}

bool FFFProgression::TryClaimCombatVictory(FName ClaimId)
{
    if (ClaimId != DuelVictoryId() || !ClaimedVictoryId.IsNone())
    {
        return false;
    }

    ClaimedVictoryId = ClaimId;
    Experience += DuelVictoryExperience;
    EarnedPoints += PointBudget;
    return true;
}

bool FFFProgression::TryClaimCraftAward()
{
    if (bCraftAward)
    {
        return false;
    }
    bCraftAward = true;
    Experience += ExperiencePerPoint;
    ++EarnedPoints;
    return true;
}

EFFSpecialtyUnlockResult FFFProgression::TryUnlockSmithing()
{
    if (!bCraftAward)
    {
        return EFFSpecialtyUnlockResult::MissingPrerequisite;
    }
    if (bSmithingUnlocked)
    {
        return EFFSpecialtyUnlockResult::AlreadyUnlocked;
    }
    if (GetAvailablePoints() < 1)
    {
        return EFFSpecialtyUnlockResult::InsufficientPoints;
    }
    bSmithingUnlocked = true;
    ++SpentPoints;
    return EFFSpecialtyUnlockResult::Unlocked;
}

bool FFFProgression::IsSpecialtyUnlocked(FName NodeId) const
{
    return UnlockedNodes.Contains(NodeId);
}

EFFSpecialtyUnlockResult FFFProgression::GetSpecialtyUnlockResult(FName NodeId) const
{
    const FFFSpecialtyNode* Node = FindSpecialty(NodeId);
    if (!Node)
    {
        return EFFSpecialtyUnlockResult::UnknownNode;
    }
    if (IsSpecialtyUnlocked(NodeId))
    {
        return EFFSpecialtyUnlockResult::AlreadyUnlocked;
    }
    if (!Node->PrerequisiteId.IsNone() && !IsSpecialtyUnlocked(Node->PrerequisiteId))
    {
        return EFFSpecialtyUnlockResult::MissingPrerequisite;
    }
    if (GetAvailablePoints() < Node->Cost)
    {
        return EFFSpecialtyUnlockResult::InsufficientPoints;
    }

    return EFFSpecialtyUnlockResult::Unlocked;
}

EFFSpecialtyUnlockResult FFFProgression::TryUnlockSpecialty(FName NodeId)
{
    const EFFSpecialtyUnlockResult Result = GetSpecialtyUnlockResult(NodeId);
    if (Result == EFFSpecialtyUnlockResult::Unlocked)
    {
        UnlockedNodes.Add(NodeId);
        SpentPoints += FindSpecialty(NodeId)->Cost;
    }
    return Result;
}

FFFCombatBonuses FFFProgression::GetCombatBonuses() const
{
    FFFCombatBonuses Bonuses;
    Bonuses.DamageBonus = static_cast<float>(SwordProficiency / ProficiencyPerRank);
    Bonuses.MaxStaminaBonus = 2.0f * static_cast<float>(DefenseProficiency / ProficiencyPerRank);
    for (const FFFSpecialtyNode& Node : GetSpecialtyNodes())
    {
        if (IsSpecialtyUnlocked(Node.Id))
        {
            Bonuses.DamageBonus += Node.Bonuses.DamageBonus;
            Bonuses.MaxStaminaBonus += Node.Bonuses.MaxStaminaBonus;
            Bonuses.MaxHealthBonus += Node.Bonuses.MaxHealthBonus;
        }
    }
    return Bonuses;
}

bool FFFProgression::IsValid() const
{
    if (!IsValidProficiency(SwordProficiency) || !IsValidProficiency(DefenseProficiency)
        || (!ClaimedVictoryId.IsNone() && ClaimedVictoryId != DuelVictoryId()))
    {
        return false;
    }

    const int32 ExpectedExperience = (ClaimedVictoryId.IsNone() ? 0 : DuelVictoryExperience)
        + (bCraftAward ? ExperiencePerPoint : 0);
    if ((bSmithingUnlocked && !bCraftAward) || Experience != ExpectedExperience || EarnedPoints != Experience / ExperiencePerPoint
        || SpentPoints < 0 || SpentPoints > EarnedPoints || UnlockedNodes.Num() > GetSpecialtyNodes().Num())
    {
        return false;
    }

    int32 TotalCost = bSmithingUnlocked ? 1 : 0;
    TSet<FName> SeenNodes;
    for (const FName NodeId : UnlockedNodes)
    {
        const FFFSpecialtyNode* Node = FindSpecialty(NodeId);
        if (!Node || SeenNodes.Contains(NodeId)
            || (!Node->PrerequisiteId.IsNone() && !SeenNodes.Contains(Node->PrerequisiteId)))
        {
            return false;
        }
        SeenNodes.Add(NodeId);
        TotalCost += Node->Cost;
    }

    return TotalCost == SpentPoints;
}

bool FFFProgression::operator==(const FFFProgression& Other) const
{
    return SwordProficiency == Other.SwordProficiency
        && DefenseProficiency == Other.DefenseProficiency
        && Experience == Other.Experience
        && EarnedPoints == Other.EarnedPoints
        && SpentPoints == Other.SpentPoints
        && bCraftAward == Other.bCraftAward
        && bSmithingUnlocked == Other.bSmithingUnlocked
        && ClaimedVictoryId == Other.ClaimedVictoryId
        && UnlockedNodes == Other.UnlockedNodes;
}

#undef LOCTEXT_NAMESPACE
