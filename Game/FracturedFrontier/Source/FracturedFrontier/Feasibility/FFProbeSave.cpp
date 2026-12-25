#include "Feasibility/FFProbeSave.h"

#include "HAL/CriticalSection.h"
#include "HAL/FileManager.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeLock.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
    constexpr uint32 Magic = 0x52504646; // FFPR
    constexpr uint32 LegacyVersion = 1;
    constexpr uint32 CurrentVersion = 2;
    constexpr int32 MaxNameLength = 64;
    constexpr int32 ProbeHeaderSize = 2 * sizeof(uint32);
    constexpr int32 MaxSnapshotSize = ProbeHeaderSize + sizeof(uint64) + 2 * (1 + MaxNameLength) + 2 + sizeof(uint32);
    constexpr uint8 DepletedFlag = 1;
    constexpr uint8 ClaimedFlag = 2;
    FCriticalSection SnapshotLock;

    enum class ESnapshot { Missing, Damaged, Protected, Valid };

    struct FSnapshot
    {
        ESnapshot Status = ESnapshot::Missing;
        uint32 Version = 0;
        uint64 Generation = 0;
        uint8 Flags = 0;
    };

    bool IsNameValid(const FString& Name, bool bAllowDot)
    {
        if (Name.IsEmpty() || Name.Len() > MaxNameLength)
        {
            return false;
        }
        for (const TCHAR Character : Name)
        {
            if (!(Character > 0 && Character < 128 && FChar::IsAlnum(Character))
                && Character != TEXT('_') && Character != TEXT('-') && !(bAllowDot && Character == TEXT('.')))
            {
                return false;
            }
        }
        return true;
    }

    bool AreNamesValid(const FString& Slot, const FString& ResourceId, const FString& OutpostId)
    {
        return IsNameValid(Slot, false) && IsNameValid(ResourceId, true) && IsNameValid(OutpostId, true);
    }

    FString GetProbeSnapshotRoot(const FString& Slot)
    {
        return FPaths::ProjectSavedDir() / TEXT("SaveGames") / TEXT("Stage3A") / Slot;
    }

    void WriteId(FMemoryWriter& Writer, const FString& Id)
    {
        uint8 Length = static_cast<uint8>(Id.Len());
        Writer << Length;
        for (const TCHAR Character : Id)
        {
            uint8 Byte = static_cast<uint8>(Character);
            Writer << Byte;
        }
    }

    bool ReadId(FMemoryReader& Reader, const FString& Expected)
    {
        uint8 Length = 0;
        Reader << Length;
        if (Reader.IsError() || Length != Expected.Len())
        {
            return false;
        }
        for (const TCHAR Character : Expected)
        {
            uint8 Byte = 0;
            Reader << Byte;
            if (Reader.IsError() || Byte != Character)
            {
                return false;
            }
        }
        return true;
    }

    FSnapshot ReadSnapshot(const FString& Path, const FString& ResourceId, const FString& OutpostId)
    {
        IFileManager& Files = IFileManager::Get();
        FSnapshot Snapshot;
        if (!Files.FileExists(*Path) && !Files.DirectoryExists(*Path))
        {
            return Snapshot;
        }

        Snapshot.Status = ESnapshot::Protected;
        TUniquePtr<FArchive> File(Files.CreateFileReader(*Path, FILEREAD_Silent));
        if (!File || File->TotalSize() < 0 || File->TotalSize() > MaxSnapshotSize)
        {
            return Snapshot;
        }
        TArray<uint8> Bytes;
        Bytes.SetNumUninitialized(static_cast<int32>(File->TotalSize()));
        if (!Bytes.IsEmpty())
        {
            File->Serialize(Bytes.GetData(), Bytes.Num());
        }
        if (!File->Close() || File->IsError())
        {
            return Snapshot;
        }
        if (Bytes.Num() < ProbeHeaderSize)
        {
            Snapshot.Status = ESnapshot::Damaged;
            return Snapshot;
        }

        FMemoryReader Reader(Bytes);
        uint32 Tag = 0;
        Reader << Tag << Snapshot.Version;
        if (Tag != Magic || (Snapshot.Version != LegacyVersion && Snapshot.Version != CurrentVersion))
        {
            return Snapshot;
        }

        Snapshot.Status = ESnapshot::Damaged;
        const int32 PayloadSize = Bytes.Num() - static_cast<int32>(sizeof(uint32));
        if (PayloadSize < ProbeHeaderSize)
        {
            return Snapshot;
        }
        uint32 Checksum = 0;
        Reader.Seek(PayloadSize);
        Reader << Checksum;
        if (Checksum != FCrc::MemCrc32(Bytes.GetData(), PayloadSize))
        {
            return Snapshot;
        }

        // Keep intact records for other authored objects and unsupported payloads.
        Snapshot.Status = ESnapshot::Protected;
        Reader.Seek(ProbeHeaderSize);
        Reader.SetLimitSize(PayloadSize);
        Reader << Snapshot.Generation;
        if (Snapshot.Generation == 0 || !ReadId(Reader, ResourceId) || !ReadId(Reader, OutpostId))
        {
            return Snapshot;
        }
        Reader << Snapshot.Flags;
        if (Snapshot.Version == LegacyVersion)
        {
            uint8 Claimed = 0;
            Reader << Claimed;
            if (Snapshot.Flags > 1 || Claimed > 1)
            {
                return Snapshot;
            }
            Snapshot.Flags |= Claimed ? ClaimedFlag : 0;
        }
        if (!Reader.IsError() && Reader.AtEnd() && Snapshot.Flags <= (DepletedFlag | ClaimedFlag))
        {
            Snapshot.Status = ESnapshot::Valid;
        }
        return Snapshot;
    }

    struct FSnapshotPair
    {
        FSnapshotPair(const FString& Slot, const FString& ResourceId, const FString& OutpostId)
        {
            const FString Root = GetProbeSnapshotRoot(Slot);
            Paths[0] = Root + TEXT("_A.sav");
            Paths[1] = Root + TEXT("_B.sav");
            Records[0] = ReadSnapshot(Paths[0], ResourceId, OutpostId);
            Records[1] = ReadSnapshot(Paths[1], ResourceId, OutpostId);

            const bool bValidA = Records[0].Status == ESnapshot::Valid;
            const bool bValidB = Records[1].Status == ESnapshot::Valid;
            if (bValidA && bValidB && Records[0].Generation == Records[1].Generation)
            {
                return;
            }
            if (bValidA || bValidB)
            {
                Current = bValidB && (!bValidA || Records[1].Generation > Records[0].Generation) ? 1 : 0;
            }
        }

        bool IsMissing() const
        {
            return Records[0].Status == ESnapshot::Missing && Records[1].Status == ESnapshot::Missing;
        }

        FString Paths[2];
        FSnapshot Records[2];
        int32 Current = INDEX_NONE;
    };
}

FFProbeSave::ELoad FFProbeSave::Load(const FString& Slot, const FString& ResourceId, const FString& OutpostId,
    FState& Out)
{
    if (!AreNamesValid(Slot, ResourceId, OutpostId))
    {
        return ELoad::Error;
    }
    FScopeLock Lock(&SnapshotLock);
    const FSnapshotPair Pair(Slot, ResourceId, OutpostId);
    if (Pair.Current == INDEX_NONE)
    {
        return Pair.IsMissing() ? ELoad::Missing : ELoad::Error;
    }
    const uint8 Flags = Pair.Records[Pair.Current].Flags;
    Out.bDepleted = (Flags & DepletedFlag) != 0;
    Out.bClaimed = (Flags & ClaimedFlag) != 0;
    return ELoad::Loaded;
}

bool FFProbeSave::Save(const FString& Slot, const FString& ResourceId, const FString& OutpostId, const FState& State)
{
    if (!AreNamesValid(Slot, ResourceId, OutpostId))
    {
        return false;
    }
    FScopeLock Lock(&SnapshotLock);
    const FSnapshotPair Pair(Slot, ResourceId, OutpostId);
    if ((Pair.Current == INDEX_NONE && !Pair.IsMissing()) || Pair.Records[0].Status == ESnapshot::Protected
        || Pair.Records[1].Status == ESnapshot::Protected)
    {
        return false;
    }
    const uint64 PreviousGeneration = Pair.Current == INDEX_NONE ? 0 : Pair.Records[Pair.Current].Generation;
    if (PreviousGeneration == MAX_uint64)
    {
        return false;
    }

    const FString& Target = Pair.Paths[Pair.Current == INDEX_NONE ? 0 : 1 - Pair.Current];
    TArray<uint8> Bytes;
    FMemoryWriter Writer(Bytes);
    uint32 Tag = Magic;
    uint32 Version = CurrentVersion;
    uint64 Generation = PreviousGeneration + 1;
    uint8 Flags = (State.bDepleted ? DepletedFlag : 0) | (State.bClaimed ? ClaimedFlag : 0);
    Writer << Tag << Version << Generation;
    WriteId(Writer, ResourceId);
    WriteId(Writer, OutpostId);
    Writer << Flags;
    uint32 Checksum = FCrc::MemCrc32(Bytes.GetData(), Bytes.Num());
    Writer << Checksum;

    // The previous generation is on the other path throughout the write and readback.
    if (!IFileManager::Get().MakeDirectory(*FPaths::GetPath(Target), true)
        || !FFileHelper::SaveArrayToFile(Bytes, *Target))
    {
        return false;
    }
    const FSnapshot Readback = ReadSnapshot(Target, ResourceId, OutpostId);
    return Readback.Status == ESnapshot::Valid && Readback.Version == CurrentVersion
        && Readback.Generation == Generation && Readback.Flags == Flags;
}

void FFProbeSave::RemoveTemporary(const FString& Slot)
{
    constexpr int32 PrefixLength = 5;
    constexpr int32 GuidLength = 32;
    FGuid Id;
    if (Slot.Len() != PrefixLength + GuidLength || !Slot.StartsWith(TEXT("Temp_"), ESearchCase::CaseSensitive)
        || !FGuid::ParseExact(Slot.Right(GuidLength), EGuidFormats::Digits, Id) || !Id.IsValid()
        || !Slot.Right(GuidLength).Equals(Id.ToString(EGuidFormats::Digits), ESearchCase::IgnoreCase))
    {
        return;
    }
    FScopeLock Lock(&SnapshotLock);
    const FString Root = GetProbeSnapshotRoot(Slot);
    IFileManager::Get().Delete(*(Root + TEXT("_A.sav")), false, false, true);
    IFileManager::Get().Delete(*(Root + TEXT("_B.sav")), false, false, true);
}
