#if WITH_DEV_AUTOMATION_TESTS

#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "FracturedFrontierCharacter.h"
#include "Homestead/FFCampPiece.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Player/FFPlayerState.h"
#include "Region/FFRegionSession.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFFRegionCameraZoomTest, "FracturedFrontier.Region.CameraZoomMenu",
    EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FFFRegionCameraZoomTest::RunTest(const FString& Parameters)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Isolated world"), World)) { return false; }
    GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
    ON_SCOPE_EXIT
    {
        GEngine->DestroyWorldContext(World);
        World->DestroyWorld(false);
    };

    UClass* CharacterClass = LoadClass<AFracturedFrontierCharacter>(nullptr,
        TEXT("/Game/FracturedFrontier/Player/BP_FFCharacter.BP_FFCharacter_C"));
    if (!TestNotNull(TEXT("Region character class"), CharacterClass)) { return false; }
    auto* Player = World->SpawnActor<AFracturedFrontierCharacter>(CharacterClass, FVector::ZeroVector, FRotator::ZeroRotator);
    auto* OtherPlayer = World->SpawnActor<AFracturedFrontierCharacter>(CharacterClass, FVector(0., 500., 0.), FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("Other player"), OtherPlayer)) { return false; }
    const auto IsBlocked = [Player] { return AFFRegionSession::IsCameraZoomBlockedFor(*Player); };
    TestFalse(TEXT("A world without a Region session allows zoom"), IsBlocked());

    // Keep the world before BeginPlay so no level setup or save work is triggered.
    auto* Session = World->SpawnActor<AFFRegionSession>();
    auto* State = World->SpawnActor<AFFPlayerState>();
    auto* Piece = World->SpawnActor<AFFCampPiece>();
    if (!TestNotNull(TEXT("Region session"), Session) || !TestNotNull(TEXT("Player state"), State)
        || !TestNotNull(TEXT("Camp piece"), Piece))
    {
        return false;
    }
    Session->Player = Player;
    Session->State = State;
    TestFalse(TEXT("Normal Region play allows zoom"), IsBlocked());

    Session->bAtForge = true;
    TestTrue(TEXT("Forge blocks zoom"), IsBlocked());
    TestFalse(TEXT("Another player's menu does not block zoom"), AFFRegionSession::IsCameraZoomBlockedFor(*OtherPlayer));
    Session->bAtForge = false;

    Session->HandleKey(EKeys::H);
    Session->TransitionFrame = MAX_uint64;
    TestTrue(TEXT("Build blocks zoom after its opening frame"), IsBlocked());
    Session->CloseMenu();
    TestTrue(TEXT("Closing a menu blocks zoom for the rest of the frame"), IsBlocked());
    Session->TransitionFrame = MAX_uint64;
    TestFalse(TEXT("Zoom resumes when the closing frame has passed"), IsBlocked());

    Session->HandleKey(EKeys::P);
    Session->TransitionFrame = MAX_uint64;
    TestTrue(TEXT("Specialties blocks zoom after its opening frame"), IsBlocked());
    Session->CloseMenu();
    Session->TransitionFrame = MAX_uint64;

    Session->OpenChest = Piece;
    TestTrue(TEXT("Storage blocks zoom"), IsBlocked());
    Session->OpenChest.Reset();
    Session->OpenAnchor = Piece;
    TestTrue(TEXT("The travel anchor menu blocks zoom"), IsBlocked());
    Session->OpenAnchor.Reset();

    Session->bEquipmentMenu = true;
    TestTrue(TEXT("The inventory menu blocks zoom"), IsBlocked());
    Session->bEquipmentMenu = false;

    Session->bBellPending = true;
    TestTrue(TEXT("Bell confirmation blocks zoom"), IsBlocked());
    Session->bBellPending = false;
    Session->BossScene = 1;
    TestTrue(TEXT("Scripted boss cameras block zoom"), IsBlocked());
    Session->BossScene = 0;

#if UE_BUILD_DEVELOPMENT
    Session->bPracticeMenu = true;
    TestTrue(TEXT("Practice selection blocks zoom"), IsBlocked());
    Session->bPracticeMenu = false;
    Session->bPracticing = true;
    TestFalse(TEXT("Active Practice combat allows zoom"), IsBlocked());
    Session->bPracticing = false;
#endif
    return true;
}

#endif
