#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/AnimSequence.h"
#include "Combat/FFCombatComponent.h"
#include "Combat/FFDuelPresentation.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

namespace
{
    constexpr double TestBladeRadius = 10.;
    constexpr double TestHiltDistance = 40.;
    const FVector TestChestOffset(0., 0., 12.);
    const FVector DuelLocation(145., 0., 0.);

    struct FReceivedSwordContact
    {
        EFFCombatResult Result;
        FFFSwordContact Contact;
    };

    struct FFFSwordDuel
    {
        UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
        UFFCombatComponent* Player = nullptr;
        UFFCombatComponent* Enemy = nullptr;
        TArray<FReceivedSwordContact> PlayerContacts;
        TArray<FReceivedSwordContact> EnemyContacts;
        TArray<EFFCombatResult> Results;

        ~FFFSwordDuel()
        {
            if (World) { World->DestroyWorld(false); }
        }

        bool Initialize(FAutomationTestBase& Test)
        {
            if (!Test.TestNotNull(TEXT("Isolated world"), World)) { return false; }
            auto* Hero = World->SpawnActor<ACharacter>();
            auto* Rival = World->SpawnActor<ACharacter>(DuelLocation, FRotator(0., 180., 0.));
            if (!Test.TestNotNull(TEXT("Hero"), Hero) || !Test.TestNotNull(TEXT("Rival"), Rival)) { return false; }
            Player = NewObject<UFFCombatComponent>(Hero);
            Player->RegisterComponent();
            Enemy = NewObject<UFFCombatComponent>(Rival);
            Enemy->ConfigureEnemy();
            Enemy->RegisterComponent();
            Player->OnSwordContact.AddLambda([this](EFFCombatResult Result, const FFFSwordContact& Contact)
            {
                PlayerContacts.Add({Result, Contact});
            });
            Enemy->OnSwordContact.AddLambda([this](EFFCombatResult Result, const FFFSwordContact& Contact)
            {
                EnemyContacts.Add({Result, Contact});
            });
            Player->OnCombatResult.AddLambda([this](auto*, auto*, EFFCombatResult Result) { Results.Add(Result); });
            return true;
        }

        void ClearEvents()
        {
            PlayerContacts.Reset();
            EnemyContacts.Reset();
            Results.Reset();
        }

        void Reset(const FVector& EnemyLocation = DuelLocation)
        {
            Player->ResetCombat();
            Enemy->ResetCombat();
            Player->GetOwner()->SetActorLocation(FVector::ZeroVector);
            Enemy->GetOwner()->SetActorLocation(EnemyLocation);
            ClearEvents();
        }

        static void Advance(UFFCombatComponent* Combat, float Seconds)
        {
            Combat->TickComponent(Seconds, LEVELTICK_All, &Combat->PrimaryComponentTick);
        }

        void AdvanceFrame(float Seconds, bool bPlayerFirst)
        {
            World->TimeSeconds += Seconds;
            Advance(bPlayerFirst ? Player : Enemy, Seconds);
            Advance(bPlayerFirst ? Enemy : Player, Seconds);
        }

        static double CapsuleRadius(UFFCombatComponent* Combat)
        {
            return CastChecked<ACharacter>(Combat->GetOwner())->GetCapsuleComponent()->GetScaledCapsuleRadius();
        }

        const FFFSwordContact* ExpectContact(FAutomationTestBase& Test, const TCHAR* Context,
            bool bPlayerDefends, EFFCombatResult Expected) const
        {
            const auto& DefenderContacts = bPlayerDefends ? PlayerContacts : EnemyContacts;
            const auto& AttackerContacts = bPlayerDefends ? EnemyContacts : PlayerContacts;
            Test.TestTrue(FString::Printf(TEXT("%s reports the normal combat result once"), Context),
                Results.Num() == 1 && Results[0] == Expected);
            Test.TestEqual(FString::Printf(TEXT("%s gives the attacker no sword contact"), Context),
                AttackerContacts.Num(), 0);
            if (!Test.TestEqual(FString::Printf(TEXT("%s gives the defender one sword contact"), Context),
                DefenderContacts.Num(), 1))
            {
                return nullptr;
            }
            Test.TestTrue(FString::Printf(TEXT("%s gives the defender matching sword outcome"), Context),
                DefenderContacts[0].Result == Expected);

            const auto* Attacker = bPlayerDefends ? Enemy : Player;
            auto* Defender = bPlayerDefends ? Player : Enemy;
            const auto& Contact = DefenderContacts[0].Contact;
            const FVector Origin = Attacker->GetOwner()->GetActorLocation() + TestChestOffset;
            const FVector Direction = (Contact.Tip - Origin).GetSafeNormal();
            const FVector Target = Defender->GetOwner()->GetActorLocation() + TestChestOffset;
            Test.TestTrue(TEXT("Contact reports finite world-space values"),
                !Contact.Base.ContainsNaN() && !Contact.Tip.ContainsNaN() && !Contact.ImpactPoint.ContainsNaN());
            Test.TestTrue(TEXT("Contact endpoints describe one radial blade sample"),
                Contact.Base.Equals(Origin + Direction * TestHiltDistance, .01)
                && Contact.Tip.Equals(Origin + Direction * Attacker->GetReach(), .01));
            Test.TestTrue(TEXT("Reported blade sample reaches the target capsule"),
                FMath::PointDistToSegment(Target, Contact.Base, Contact.Tip) <= CapsuleRadius(Defender) + TestBladeRadius + .1);
            Test.TestTrue(TEXT("Impact point lies near both the target and the sampled blade"),
                FVector::Dist2D(Contact.ImpactPoint, Target) <= CapsuleRadius(Defender) + TestBladeRadius + .1
                && FMath::PointDistToSegment(Contact.ImpactPoint, Contact.Base, Contact.Tip) <= TestBladeRadius + .1);
            return &Contact;
        }

        UBoxComponent* AddWall(const FVector& Location, const FVector& Extent) const
        {
            AActor* Wall = World->SpawnActor<AActor>();
            if (!Wall) { return nullptr; }
            auto* Box = NewObject<UBoxComponent>(Wall);
            Wall->SetRootComponent(Box);
            Box->SetBoxExtent(Extent);
            Box->SetCollisionProfileName(TEXT("BlockAll"));
            Box->SetWorldLocation(Location);
            Box->RegisterComponent();
            return Box;
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordContactGeometryTest, "FracturedFrontier.Combat.SwordContact.Geometry",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordContactGeometryTest::RunTest(const FString& Parameters)
{
    FFFSwordDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    const double TargetRadius = Duel.CapsuleRadius(Duel.Enemy);
    const FVector FirstDirection = FVector::ForwardVector.RotateAngleAxis(60., FVector::UpVector);
    // Start just inside the expanded capsule at the hilt so the first sweep begins overlapped.
    Duel.Reset(FirstDirection * (TestHiltDistance + TargetRadius + TestBladeRadius - 5.));
    TestTrue(TEXT("Close attack starts"), Duel.Player->TryAttack());
    Duel.Advance(Duel.Player, .18f);
    TestTrue(TEXT("Windup gives no sword contact"), Duel.EnemyContacts.IsEmpty() && Duel.PlayerContacts.IsEmpty());
    FVector FirstBase, FirstTip;
    Duel.Player->GetBladeEndpoints(FirstBase, FirstTip);
    for (const float Step : {.017f, .031f, .056f, .062f, .5f})
    {
        Duel.Advance(Duel.Player, Step);
    }
    if (const auto* Contact = Duel.ExpectContact(*this, TEXT("Close hit across uneven frames"), false, EFFCombatResult::Hit))
    {
        TestTrue(TEXT("Close contact preserves the first active blade pose"),
            Contact->Base.Equals(FirstBase, .01) && Contact->Tip.Equals(FirstTip, .01));
    }

    const double FurthestContact = Duel.Player->GetReach() + TargetRadius + TestBladeRadius;
    Duel.Reset(FVector(FurthestContact - 3., 0., 0.));
    TestTrue(TEXT("Attack near maximum reach starts"), Duel.Player->TryAttack());
    Duel.Advance(Duel.Player, .7f);
    if (const auto* Contact = Duel.ExpectContact(*this, TEXT("Tip hit in one frame spanning the swing"), false, EFFCombatResult::Hit))
    {
        TestTrue(TEXT("Tip contact preserves the near-forward sample from inside the frame"),
            Contact->Tip.X > Duel.Player->GetReach() - 2.);
    }

    Duel.Reset(FVector(FurthestContact + 1., 0., 0.));
    TestTrue(TEXT("Out-of-range attack starts"), Duel.Player->TryAttack());
    Duel.Advance(Duel.Player, .7f);
    TestTrue(TEXT("Out-of-range swing gives no combat or sword result"),
        Duel.Results.IsEmpty() && Duel.PlayerContacts.IsEmpty() && Duel.EnemyContacts.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordHeavyThrustContactTest, "FracturedFrontier.Combat.SwordContact.HeavyThrust",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordHeavyThrustContactTest::RunTest(const FString& Parameters)
{
    FFFSwordDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }
    const double Reach = Duel.Player->GetReach();
    const double MaximumContact = Reach + Duel.CapsuleRadius(Duel.Enemy) + TestBladeRadius;
    Duel.Reset(FVector(340., 0., 0.));
    TestTrue(TEXT("Player heavy starts as a committed thrust"), Duel.Player->TryAttack(true)
        && Duel.Player->IsThrustAttack() && !Duel.Player->IsOverheadAttack());
    TestEqual(TEXT("Heavy stamina cost is unchanged"), Duel.Player->GetStamina(), 62.f);
    Duel.Advance(Duel.Player, .459f);
    TestTrue(TEXT("Heavy is still winding up before 460 ms"), Duel.Player->GetPhase() == EFFCombatPhase::Windup);
    Duel.Advance(Duel.Player, .0011f);
    TestTrue(TEXT("Heavy enters its original active window"), Duel.Player->GetPhase() == EFFCombatPhase::Active);
    FVector StartBase, StartTip;
    Duel.Player->GetBladeEndpoints(StartBase, StartTip);
    TestTrue(TEXT("Thrust begins retracted and in front of the body"), StartTip.X < 80. && StartBase.X >= 11.9);
    // A change in actor facing after commitment cannot redirect the blade.
    Duel.Player->GetOwner()->SetActorRotation(FRotator(0., 90., 0.));
    FVector LastTip = StartTip;
    for (int32 Index = 0; Index < 10; ++Index)
    {
        Duel.Advance(Duel.Player, .02f);
        FVector Base, Tip;
        Duel.Player->GetBladeEndpoints(Base, Tip);
        TestTrue(TEXT("Point advances monotonically along a narrow fixed line"), Tip.X >= LastTip.X - .01
            && Tip.X <= Reach + .01 && FMath::Abs(Tip.Y) <= 12.1 && Base.X >= 11.9 && Base.X < Tip.X);
        TestTrue(TEXT("Blade stays at chest height"), FMath::IsNearlyEqual(Tip.Z, TestChestOffset.Z, .01));
        LastTip = Tip;
    }
    TestTrue(TEXT("Thrust preserves maximum reach and finishes centered"), LastTip.Equals(FVector(Reach, 0., 12.), .01));
    TestTrue(TEXT("Heavy enters recovery after 200 ms active"), Duel.Player->GetPhase() == EFFCombatPhase::Recovery);
    Duel.Advance(Duel.Player, .479f);
    TestTrue(TEXT("Original heavy recovery is still committed"), Duel.Player->GetPhase() == EFFCombatPhase::Recovery);
    Duel.Advance(Duel.Player, .001f);
    TestTrue(TEXT("Original heavy recovery completes"), Duel.Player->IsIdle());
    Duel.Player->GetOwner()->SetActorRotation(FRotator::ZeroRotator);

    // A hitch crossing the entire active window must still find the target once.
    for (const FVector Target : {DuelLocation, FVector(MaximumContact - 2., 0., 0.)})
    {
        Duel.Reset(Target);
        TestTrue(TEXT("Heavy starts against a forward target"), Duel.Player->TryAttack(true));
        Duel.Advance(Duel.Player, .46f);
        TestTrue(TEXT("Windup cannot hit"), Duel.EnemyContacts.IsEmpty());
        Duel.Advance(Duel.Player, .75f);
        TestEqual(TEXT("Heavy retains its 44 damage"), Duel.Enemy->GetHealth(), 56.f);
        if (TestEqual(TEXT("Only one thrust contact per target"), Duel.EnemyContacts.Num(), 1))
        {
            const auto& Contact = Duel.EnemyContacts[0].Contact;
            TestTrue(TEXT("Contact records the actual narrow blade sample"), Contact.Tip.X <= Reach + .01
                && FMath::Abs(Contact.Tip.Y) <= 12.1 && Contact.Base.X >= 11.9
                && FMath::PointDistToSegment(Target + TestChestOffset, Contact.Base, Contact.Tip)
                    <= Duel.CapsuleRadius(Duel.Enemy) + TestBladeRadius + .1);
        }
    }
    for (const FVector Target : {FVector(100., 100., 0.), FVector(100., -100., 0.),
        FVector(MaximumContact + 1., 0., 0.), FVector(-100., 0., 0.)})
    {
        Duel.Reset(Target);
        TestTrue(TEXT("Heavy starts even with a target outside its line"), Duel.Player->TryAttack(true));
        Duel.Advance(Duel.Player, 1.2f);
        TestTrue(TEXT("Side, rear and out-of-range targets are not struck"), Duel.Results.IsEmpty()
            && Duel.EnemyContacts.IsEmpty() && Duel.Enemy->GetHealth() == 100.f);
    }
    Duel.Reset();
    TestTrue(TEXT("Enemy heavy remains a radial swing"), Duel.Enemy->TryAttack(true) && !Duel.Enemy->IsThrustAttack());
    FVector EnemyBase, EnemyTip;
    Duel.Enemy->GetBladeEndpoints(EnemyBase, EnemyTip);
    TestTrue(TEXT("Enemy heavy retains its original radial span"), FMath::IsNearlyEqual(
        FVector::Distance(EnemyBase, EnemyTip), Duel.Enemy->GetReach() - TestHiltDistance, .01));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordContactOutcomesTest, "FracturedFrontier.Combat.SwordContact.Outcomes",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordContactOutcomesTest::RunTest(const FString& Parameters)
{
    FFFSwordDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    Duel.Enemy->ResetCombat(1.f);
    TestTrue(TEXT("Lethal sword attack starts"), Duel.Player->TryAttack());
    Duel.Advance(Duel.Player, .7f);
    Duel.ExpectContact(*this, TEXT("Lethal sword hit"), false, EFFCombatResult::Killed);

    Duel.Reset();
    TestTrue(TEXT("Parried sword attack starts"), Duel.Enemy->TryAttack());
    Duel.Advance(Duel.Enemy, .69f);
    TestTrue(TEXT("Guard opens within the parry window"), Duel.Player->StartGuard());
    Duel.AdvanceFrame(.12f, true);
    Duel.ExpectContact(*this, TEXT("Parry"), true, EFFCombatResult::Parried);

    Duel.Reset();
    TestTrue(TEXT("Guard starts for repeated heavy strikes"), Duel.Player->StartGuard());
    Duel.Advance(Duel.Player, .25f);
    for (int32 Swing = 0; Swing < 3; ++Swing)
    {
        Duel.Enemy->ResetCombat();
        Duel.ClearEvents();
        TestTrue(TEXT("Heavy blow into guard starts"), Duel.Enemy->TryAttack(true));
        Duel.Advance(Duel.Enemy, 1.4f);
        const bool bGuardBroken = Swing == 2;
        Duel.ExpectContact(*this, bGuardBroken ? TEXT("Guard break") : TEXT("Block"), true,
            bGuardBroken ? EFFCombatResult::GuardBroken : EFFCombatResult::Blocked);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordContactParryTimingTest, "FracturedFrontier.Combat.SwordContact.ParryTiming",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordContactParryTimingTest::RunTest(const FString& Parameters)
{
    FFFSwordDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    // Place the defender on the first active blade pose so the contact time is the windup end
    // at every frame rate. Later samples on the arc can vary with sweep subdivision.
    const FVector EnemyLocation = FVector::ForwardVector.RotateAngleAxis(60., FVector::UpVector) * 110.;
    for (bool bBellbreaker : {false, true})
    {
        if (bBellbreaker)
        {
            Duel.Enemy->ConfigureBellbreaker();
        }
        const float Windup = bBellbreaker ? .65f : .70f;
        for (int32 Milliseconds : {0, 239, 240, 241})
        {
            const float GuardAgeAtContact = Milliseconds / 1000.f;
            const bool bExpectedParry = Milliseconds < 240;
            for (int32 Rate : {30, 60, 120, 0})
            {
                const float Step = Rate ? 1.f / Rate : .5f;
                const FString Timing = Rate ? FString::Printf(TEXT("%d FPS"), Rate) : TEXT("500 ms hitch");
                for (bool bPlayerFirst : {false, true})
                {
                    const FString Case = FString::Printf(TEXT("%s blade at %d ms, %s, %s first"),
                        bBellbreaker ? TEXT("Bellbreaker") : TEXT("Warden"), Milliseconds, *Timing,
                        bPlayerFirst ? TEXT("defender") : TEXT("attacker"));
                    Duel.Reset(EnemyLocation);
                    TestTrue(Case + TEXT(" starts the swing"), Duel.Enemy->TryAttack());
                    Duel.AdvanceFrame(Windup - GuardAgeAtContact, bPlayerFirst);
                    TestTrue(Case + TEXT(" raises guard before contact"),
                        Duel.Results.IsEmpty() && Duel.Player->StartGuard());
                    for (int32 Frame = 0; Frame < FMath::CeilToInt32(.3f / Step); ++Frame)
                    {
                        Duel.AdvanceFrame(Step, bPlayerFirst);
                    }
                    Duel.ExpectContact(*this, *Case, true,
                        bExpectedParry ? EFFCombatResult::Parried : EFFCombatResult::Blocked);
                    TestEqual(Case + TEXT(" stamina after contact"), Duel.Player->GetStamina(), bExpectedParry ? 95.f : 73.f);
                    TestEqual(Case + TEXT(" interrupts only when parried"),
                        Duel.Enemy->GetPhase() == EFFCombatPhase::Stagger, bExpectedParry);
                }
            }
        }
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordContactExclusionsTest, "FracturedFrontier.Combat.SwordContact.Exclusions",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordContactExclusionsTest::RunTest(const FString& Parameters)
{
    FFFSwordDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }

    auto* FrontWall = Duel.AddWall(FVector(75., 0., 0.), FVector(5., 90., 100.));
    auto* SideWall = Duel.AddWall(FVector(75., 100., 0.), FVector(65., 5., 100.));
    if (!TestNotNull(TEXT("Front wall"), FrontWall) || !TestNotNull(TEXT("Side wall"), SideWall)) { return false; }
    TestTrue(TEXT("Sword attack behind front wall starts"), Duel.Player->TryAttack());
    Duel.Advance(Duel.Player, .7f);
    TestTrue(TEXT("Front wall gives no combat or sword result"),
        Duel.Results.IsEmpty() && Duel.PlayerContacts.IsEmpty() && Duel.EnemyContacts.IsEmpty());

    FrontWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Duel.Reset();
    TestTrue(TEXT("Sword attack past a side wall starts"), Duel.Player->TryAttack());
    Duel.Advance(Duel.Player, .7f);
    Duel.ExpectContact(*this, TEXT("Hit with a side wall nearby"), false, EFFCombatResult::Hit);

    SideWall->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Duel.Reset();
    TestTrue(TEXT("Sword attack against a dodge starts"), Duel.Enemy->TryAttack());
    Duel.Advance(Duel.Enemy, .72f);
    TestTrue(TEXT("Dodge starts before the sword reaches the player"), Duel.Player->TryDodge(FVector::RightVector));
    Duel.Advance(Duel.Player, .1f);
    // Let the blade reach the player's new lateral position during the dodge window.
    Duel.Advance(Duel.Enemy, .14f);
    TestTrue(TEXT("Dodge produces a combat result"), Duel.Results.Num() == 1 && Duel.Results[0] == EFFCombatResult::Dodged);
    TestTrue(TEXT("Dodge produces no sword contact"), Duel.PlayerContacts.IsEmpty() && Duel.EnemyContacts.IsEmpty());

    Duel.Reset();
    Duel.Enemy->ConfigureBellbreaker();
    Duel.Enemy->ResetCombat(100.f);
    TestTrue(TEXT("Sword strike starts the Bellbreaker fracture"), Duel.Player->TryAttack());
    Duel.Advance(Duel.Player, .7f);
    Duel.Enemy->ResumeAfterFracture();
    Duel.Player->ResumeAfterFracture();
    Duel.ClearEvents();
    Duel.Enemy->ShockFloor(*Duel.Player, .1f);
    TestTrue(TEXT("Floor shock hits and produces a combat result"),
        Duel.Results.Num() == 1 && Duel.Results[0] == EFFCombatResult::Hit);
    TestTrue(TEXT("Floor shock produces no sword contact"), Duel.PlayerContacts.IsEmpty() && Duel.EnemyContacts.IsEmpty());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFSwordPresentationTest, "FracturedFrontier.Combat.SwordContact.Presentation",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFSwordPresentationTest::RunTest(const FString& Parameters)
{
    FFFSwordDuel Duel;
    if (!Duel.Initialize(*this)) { return false; }
    auto* Mannequin = LoadObject<USkeletalMesh>(nullptr,
        TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn_Simple.SKM_Quinn_Simple"));
    if (!TestNotNull(TEXT("Skeletal mesh with an animated hand socket"), Mannequin)) { return false; }
    auto* Fighter = CastChecked<ACharacter>(Duel.Player->GetOwner());
    auto* Mesh = Fighter->GetMesh();
    Mesh->SetSkeletalMesh(Mannequin);
    auto* Visual = NewObject<UFFDuelPresentation>(Fighter);
    Visual->RegisterComponent();
    Visual->Initialize(Duel.Player, false);
    if (!TestNotNull(TEXT("Sword attached"), Visual->Steel.Get())) { return false; }
    // Verify runtime selection, not only the existence of the authoring assets.
    const auto CheckClip = [&](const TCHAR* Label, const UAnimSequence* Clip, const TCHAR* Expected)
    {
        TestEqual(Label, GetNameSafe(Clip), FString(Expected));
    };
    CheckClip(TEXT("Player uses the approved opening"), Visual->OpeningStrike.Get(), TEXT("AS_FFSwordOpen_WristTest"));
    CheckClip(TEXT("Player uses the coordinated delayed return"), Visual->ReturnStrike.Get(), TEXT("AS_FFSwordReturn_CoordinatedTest"));
    CheckClip(TEXT("Player uses the coordinated linked return"), Visual->LinkedReturnStrike.Get(), TEXT("AS_FFSwordLinkedReturn_CoordinatedTest"));
    CheckClip(TEXT("Player uses the edge-ready delayed third"), Visual->DiagonalStrike.Get(), TEXT("AS_FFSwordDiagonal_EdgeReadyTest"));
    CheckClip(TEXT("Player uses the edge-ready linked third"), Visual->LinkedDiagonalStrike.Get(), TEXT("AS_FFSwordLinkedDiagonal_EdgeReadyTest"));
    CheckClip(TEXT("Player uses the knee-aligned heavy thrust"), Visual->HeavyStrike.Get(), TEXT("AS_FFSwordHeavy_ThrustV5"));
    CheckClip(TEXT("Player overhead cut remains unchanged"), Visual->OverheadStrike.Get(), TEXT("AS_FFSwordOverhead"));
    TestTrue(TEXT("Player has the matching locomotion carry"), Visual->CarryPose != nullptr);

    auto* Rival = CastChecked<ACharacter>(Duel.Enemy->GetOwner());
    Rival->GetMesh()->SetSkeletalMesh(Mannequin);
    auto* EnemyVisual = NewObject<UFFDuelPresentation>(Rival);
    EnemyVisual->RegisterComponent();
    EnemyVisual->Initialize(Duel.Enemy, true);
    CheckClip(TEXT("Enemy opening remains unchanged"), EnemyVisual->OpeningStrike.Get(), TEXT("AS_FFSwordOpen"));
    CheckClip(TEXT("Enemy delayed return remains unchanged"), EnemyVisual->ReturnStrike.Get(), TEXT("AS_FFSwordReturn"));
    CheckClip(TEXT("Enemy linked return remains unchanged"), EnemyVisual->LinkedReturnStrike.Get(), TEXT("AS_FFSwordLinkedReturn"));
    CheckClip(TEXT("Enemy delayed third remains unchanged"), EnemyVisual->DiagonalStrike.Get(), TEXT("AS_FFSwordDiagonal"));
    CheckClip(TEXT("Enemy linked third remains unchanged"), EnemyVisual->LinkedDiagonalStrike.Get(), TEXT("AS_FFSwordLinkedDiagonal"));
    CheckClip(TEXT("Enemy heavy sweep remains unchanged"), EnemyVisual->HeavyStrike.Get(), TEXT("AS_FFSwordHeavy"));
    CheckClip(TEXT("Enemy overhead remains unchanged"), EnemyVisual->OverheadStrike.Get(), TEXT("AS_FFSwordOverhead"));
    TestTrue(TEXT("Enemy does not receive the player carry"), EnemyVisual->CarryPose == nullptr);

    UStaticMeshComponent* Point = Visual->SwordPoint;
    if (!TestNotNull(TEXT("Visible sword point"), Point)) { return false; }
    const FBox Bounds = Point->GetStaticMesh()->GetBoundingBox();
    const FVector Apex(Bounds.GetCenter().X, Bounds.GetCenter().Y, Bounds.Max.Z);

    // Move the hand independently of the native sweep. The grip stays in the palm at every sample.
    Duel.Reset(FVector(340., 0., 0.));
    auto CheckArc = [&](bool bHeavy, float Windup, float SampleStep)
    {
        Duel.Player->ResetCombat();
        TestTrue(TEXT("Sword swing starts"), Duel.Player->TryAttack(bHeavy));
        Duel.Advance(Duel.Player, Windup);
        for (int32 Index = 0; Index < 5; ++Index)
        {
            Mesh->SetRelativeLocation(FVector(0., Index * 6. - 12., -85.));
            const auto Phase = Duel.Player->GetPhase();
            TestTrue(TEXT("Sampling active swing"), Phase == EFFCombatPhase::Active);
            Visual->UpdateSword(Phase, Duel.Player->GetPhaseProgress());
            FVector Base, Tip;
            Duel.Player->GetBladeEndpoints(Base, Tip);
            const FVector Rendered = Point->GetComponentTransform().TransformPosition(Apex);
            const FVector Palm = FMath::Lerp(Mesh->GetSocketLocation(TEXT("hand_r")),
                Mesh->GetSocketLocation(TEXT("middle_01_r")), .57);
            TestEqual(TEXT("Visible tip matches the combat sample"), Rendered, Tip, .01f);
            TestTrue(TEXT("Grip stays in the palm"), Visual->Sword->GetComponentLocation().Equals(Palm, .01));
            Duel.Advance(Duel.Player, SampleStep);
        }
    };
    CheckArc(false, .18f, .028f);
    CheckArc(true, .46f, .04f);

    Duel.Reset();
    TestTrue(TEXT("Strike for hitch feedback"), Duel.Enemy->TryAttack());
    Duel.Advance(Duel.Enemy, 1.5f);
    const auto* Sample = Duel.ExpectContact(*this, TEXT("Hitch"), true, EFFCombatResult::Hit);
    if (!Sample) { return false; }
    Visual->UpdateImpact(1.5f);
    TestTrue(TEXT("First frame still shows the accepted impact after a hitch"),
        Visual->ImpactLight->IsVisible() && Visual->ImpactLight->GetComponentLocation().Equals(Sample->ImpactPoint, .01));
    Visual->UpdateImpact(.5f);
    TestFalse(TEXT("Impact light clears"), Visual->ImpactLight->IsVisible());
    for (const auto& Spark : Visual->Sparks)
    {
        TestFalse(TEXT("Contact sparks clear"), Spark->IsVisible());
    }
    Visual->SetPlayerBuckler(true);
    if (!TestTrue(TEXT("Practice buckler attached"), Visual->HasPlayerBuckler())) { return false; }
    const FVector GuardTarget = FVector::ForwardVector.RotateAngleAxis(60., FVector::UpVector) * 110.;
    for (const float GuardAge : {.10f, .30f})
    {
        const bool bParry = GuardAge < .24f;
        Duel.Reset(GuardTarget);
        TestTrue(TEXT("Enemy attacks the buckler fighter"), Duel.Enemy->TryAttack());
        Duel.AdvanceFrame(.70f - GuardAge, true);
        TestTrue(TEXT("Same guard input raises the buckler"), Duel.Player->StartGuard());
        Visual->UpdateEffects(EFFCombatPhase::Guard, 0.f, 0.f);
        TestFalse(TEXT("Sword does not glow for a buckler parry window"), Visual->SwordLight->IsVisible());
        Duel.AdvanceFrame(.31f, true);
        const auto* Defense = Duel.ExpectContact(*this, TEXT("Buckler contact"), true,
            bParry ? EFFCombatResult::Parried : EFFCombatResult::Blocked);
        if (!Defense) { return false; }
        Visual->UpdateImpact(0.f);
        const FVector Local = Visual->Buckler->GetComponentTransform().InverseTransformPosition(
            Visual->ImpactLight->GetComponentLocation());
        TestTrue(TEXT("Resolved defense sparks appear on the shield face"), Visual->ImpactLight->IsVisible()
            && FMath::IsNearlyEqual(Local.Z, 10.5, .01) && Local.Size2D() <= 13.01);
        TestEqual(TEXT("Buckler preserves the defense stamina cost"), Duel.Player->GetStamina(), bParry ? 95.f : 73.f);
        TestEqual(TEXT("Only a successful parry staggers the enemy"),
            Duel.Enemy->GetPhase() == EFFCombatPhase::Stagger, bParry);
        TestEqual(TEXT("Both valid defenses preserve health"), Duel.Player->GetHealth(), 100.f);
    }
    Visual->SetPlayerBuckler(false);
    // Reuse the same rig for the shorter weapon and the vertical attack.
    Duel.Reset(FVector(340., 0., 0.));
    Duel.Player->ConfigureBellbreaker();
    CheckArc(false, .65f, .04f);
    CheckArc(true, 1.35f, .052f);
    return true;
}

#endif
