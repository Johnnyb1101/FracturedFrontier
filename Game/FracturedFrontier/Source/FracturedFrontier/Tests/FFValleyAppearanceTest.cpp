#if WITH_DEV_AUTOMATION_TESTS

#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/AutomationTest.h"
#include "Tests/AutomationCommon.h"
#include "Workshop/FFWorkshopSite.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFValleyAppearanceTest, "FracturedFrontier.World.ValleySiteAppearance",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FFFValleyAppearanceTest::RunTest(const FString& Parameters)
{
    if (!AutomationOpenMap(TEXT("/Game/FracturedFrontier/WorldArt/Valley/L_FFValleyArt"), true))
    {
        AddError(TEXT("Could not open the valley art map"));
        return false;
    }

    AddCommand(new FFunctionLatentCommand([this, Start = -1.]() mutable
    {
        UWorld* World = AutomationCommon::GetAnyGameWorld();
        TMap<int32, AFFWorkshopSite*> Sites;
        if (World && World->HasBegunPlay() && World->GetMapName().EndsWith(TEXT("L_FFValleyArt")))
        {
            for (TActorIterator<AFFWorkshopSite> It(World); It; ++It)
            {
                TestFalse(TEXT("Site IDs must be unique"), Sites.Contains(It->SiteId));
                Sites.Add(It->SiteId, *It);
            }
        }
        if (!Sites.Contains(0) || !Sites[0]->OnUse.IsBound())
        {
            if (Start < 0.)
            {
                Start = FPlatformTime::Seconds();
            }
            if (FPlatformTime::Seconds() - Start < 5.)
            {
                return false;
            }
            AddError(TEXT("The valley art map did not initialize its workshop sites"));
            return true;
        }

        TestEqual(TEXT("Valley site count"), Sites.Num(), 6);
        for (const int32 Id : {0, 1, 2, 3, 5, 7})
        {
            AFFWorkshopSite* Site = Sites.FindRef(Id);
            const FString Label = FString::Printf(TEXT("Site %d "), Id);
            if (!TestNotNull(Label + TEXT("exists"), Site))
            {
                continue;
            }
            TestTrue(Label + TEXT("has an interaction handler"), Site->OnUse.IsBound());
            if (Id == 1 || Id == 3)
            {
                const TInlineComponentArray<UStaticMeshComponent*> Parts(Site);
                TestTrue(Label + TEXT("keeps its procedural parts"), !Site->AvailableMesh && !Site->UnavailableMesh
                    && Parts.ContainsByPredicate([](const UStaticMeshComponent* Part)
                    {
                        return Part->IsA<UInstancedStaticMeshComponent>() && Part->IsRegistered() && Part->IsVisible();
                    }));
                continue;
            }
            auto* Aim = Cast<UBoxComponent>(Site->GetDefaultSubobjectByName(TEXT("AimBounds")));
            auto* Pawn = Cast<UBoxComponent>(Site->GetDefaultSubobjectByName(TEXT("PawnBounds")));
            if (!TestNotNull(Label + TEXT("has aim bounds"), Aim)
                || !TestNotNull(Label + TEXT("has pawn bounds"), Pawn)
                || !TestTrue(Label + TEXT("has two distinct meshes"), Site->AvailableMesh && Site->UnavailableMesh
                    && Site->AvailableMesh.Get() != Site->UnavailableMesh.Get()))
            {
                continue;
            }
            const FVector AimExtent = Id == 7 ? FVector(57, 110, 67) : FVector(55, 56, 67);
            const FVector PawnExtent = Id == 7 ? FVector(48, 95, 43) : Id == 2 ? FVector(50, 42, 36) : FVector(40, 42, 29);
            auto Check = [&](bool bFull)
            {
                const TInlineComponentArray<UStaticMeshComponent*> CurrentParts(Site);
                TestEqual(Label + TEXT("keeps two components"), CurrentParts.Num(), 2);
                int32 FullCount = 0;
                for (UStaticMeshComponent* Part : CurrentParts)
                {
                    const bool bFullPart = Part->GetStaticMesh() == Site->AvailableMesh.Get();
                    FullCount += bFullPart ? 1 : 0;
                    TestTrue(Label + TEXT("uses the authored mesh pair"), bFullPart || Part->GetStaticMesh() == Site->UnavailableMesh.Get());
                    TestEqual(Label + Part->GetName() + TEXT(" visibility"), Part->IsVisible(), bFullPart == bFull);
                    TestTrue(Label + TEXT("visuals are registered and decorative"), Part->IsRegistered()
                        && Part->GetCollisionEnabled() == ECollisionEnabled::NoCollision
                        && !Part->GetGenerateOverlapEvents() && !Part->CanEverAffectNavigation());
                }
                TestEqual(Label + TEXT("has exactly one available mesh"), FullCount, 1);
                TestTrue(Label + TEXT("keeps its interaction target"), Aim->GetUnscaledBoxExtent().Equals(AimExtent)
                    && Aim->GetCollisionEnabled() == ECollisionEnabled::QueryOnly
                    && Aim->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block
                    && Aim->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Ignore);
                TestTrue(Label + TEXT("keeps its pawn collision"), Pawn->GetUnscaledBoxExtent().Equals(PawnExtent)
                    && Pawn->GetCollisionEnabled() == (Id == 5 ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly)
                    && Pawn->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Ignore
                    && Pawn->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Block);
            };
            // A fresh daytime session starts with dormant moon herbs.
            Check(Id != 5);
            Site->SetAvailable(false);
            Check(false);
            Site->SetAvailable(true);
            Check(true);
            Site->SetAvailable(Id != 5);
        }
        return true;
    }));
    return true;
}

#endif
