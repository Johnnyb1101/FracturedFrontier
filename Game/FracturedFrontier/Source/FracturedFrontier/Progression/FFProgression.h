#pragma once

#include "CoreMinimal.h"
#include "FFProgression.generated.h"

enum class EFFSpecialtyUnlockResult : uint8
{
    Unlocked,
    AlreadyUnlocked,
    UnknownNode,
    MissingPrerequisite,
    InsufficientPoints,
    NotAuthorized
};

struct FFFCombatBonuses
{
    float DamageBonus = 0.0f;
    float MaxStaminaBonus = 0.0f;
    float MaxHealthBonus = 0.0f;
};

struct FFFSpecialtyNode
{
    FName Id;
    FText Name;
    FText Description;
    int32 Cost;
    FName PrerequisiteId;
    FFFCombatBonuses Bonuses;
};

USTRUCT()
struct FRACTUREDFRONTIER_API FFFProgression
{
    GENERATED_BODY()

public:
    static constexpr int32 MaxProficiency = 12;
    static constexpr int32 ExperiencePerPoint = 50;
    static constexpr int32 PointBudget = 2;

    static FName DuelVictoryId();
    static TConstArrayView<FFFSpecialtyNode> GetSpecialtyNodes();
    static FText GetUnlockResultText(EFFSpecialtyUnlockResult Result);

    int32 GetSwordProficiency() const { return SwordProficiency; }
    int32 GetDefenseProficiency() const { return DefenseProficiency; }
    int32 GetExperience() const { return Experience; }
    bool HasCraftAward() const { return bCraftAward; }
    bool IsSmithingUnlocked() const { return bSmithingUnlocked; }
    int32 GetEarnedPoints() const { return EarnedPoints; }
    int32 GetSpentPoints() const { return SpentPoints; }
    int32 GetAvailablePoints() const { return EarnedPoints - SpentPoints; }
    FName GetClaimedVictoryId() const { return ClaimedVictoryId; }
    bool IsSpecialtyUnlocked(FName NodeId) const;
    EFFSpecialtyUnlockResult GetSpecialtyUnlockResult(FName NodeId) const;
    FFFCombatBonuses GetCombatBonuses() const;

private:
    friend class AFFPlayerState;
    friend class UFFCombatSaveGame;
    friend class UFFWorkshopSaveGame;

    bool TryClaimCraftAward();
    EFFSpecialtyUnlockResult TryUnlockSmithing();

    bool RecordSwordHit();
    bool RecordEffectiveDefense();
    bool TryClaimCombatVictory(FName ClaimId);
    EFFSpecialtyUnlockResult TryUnlockSpecialty(FName NodeId);
    bool IsValid() const;
    bool operator==(const FFFProgression& Other) const;

    UPROPERTY(SaveGame)
    int32 SwordProficiency = 0;

    UPROPERTY(SaveGame)
    int32 DefenseProficiency = 0;

    UPROPERTY(SaveGame)
    int32 Experience = 0;

    UPROPERTY(SaveGame)
    int32 EarnedPoints = 0;

    UPROPERTY(SaveGame)
    int32 SpentPoints = 0;

    UPROPERTY(SaveGame)
    FName ClaimedVictoryId;

    UPROPERTY(SaveGame)
    TArray<FName> UnlockedNodes;

    UPROPERTY(SaveGame)
    bool bCraftAward = false;

    UPROPERTY(SaveGame)
    bool bSmithingUnlocked = false;
};
