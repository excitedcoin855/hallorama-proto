#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaDevBarSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaTypes.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UHalloramaSkyWarpSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TraceLogger = FHalloramaTraceLogger::GetDefault();
	LoadDistrictMapPaths();
}

void UHalloramaSkyWarpSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WarpTimerHandle);
		World->GetTimerManager().ClearTimer(CurtainFadeTimerHandle);
	}
	CurrentPhase = EHalloramaWarpPhase::Idle;
	Super::Deinitialize();
}

bool UHalloramaSkyWarpSubsystem::IsLiveGameplayWorld()
{
	return !IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport != nullptr;
}

void UHalloramaSkyWarpSubsystem::LoadDistrictMapPaths()
{
	DistrictMapPaths.Empty();
	const FString DistrictsDir = HalloramaRepoPaths::GetDistrictsDir();
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(DistrictsDir, TEXT("*.json")), true, false);
	for (const FString& FileName : Files)
	{
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FPaths::Combine(DistrictsDir, FileName)))
		{
			continue;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			continue;
		}
		FString Did, MapPath;
		if (Root->TryGetStringField(TEXT("district_id"), Did) && Root->TryGetStringField(TEXT("ue_map_path"), MapPath))
		{
			DistrictMapPaths.Add(Did, MapPath);
		}
	}
}

FString UHalloramaSkyWarpSubsystem::GetMapPathForDistrict(const FString& DistrictId) const
{
	if (const FString* Found = DistrictMapPaths.Find(DistrictId.ToUpper()))
	{
		return *Found;
	}
	return FString();
}

void UHalloramaSkyWarpSubsystem::PlayArrivalFadeIn()
{
	if (!IsLiveGameplayWorld())
	{
		CurtainAlpha = 0.0f;
		OnWarpCurtainChanged.Broadcast(0.0f, EHalloramaWarpPhase::Idle);
		return;
	}
	CurtainAlpha = 1.0f;
	OnWarpCurtainChanged.Broadcast(CurtainAlpha, EHalloramaWarpPhase::WarpingIn);
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			CurtainFadeTimerHandle,
			this,
			&UHalloramaSkyWarpSubsystem::HandleCurtainFadeStep,
			0.04f,
			true
		);
	}
}

void UHalloramaSkyWarpSubsystem::HandleCurtainFadeStep()
{
	CurtainAlpha = FMath::Max(0.0f, CurtainAlpha - 0.12f);
	if (CurtainAlpha <= 0.0f)
	{
		if (UWorld* World = GetWorld())
		{
			World->GetTimerManager().ClearTimer(CurtainFadeTimerHandle);
		}
		CurrentPhase = EHalloramaWarpPhase::Idle;
		OnWarpCurtainChanged.Broadcast(0.0f, EHalloramaWarpPhase::Idle);
	}
	else
	{
		OnWarpCurtainChanged.Broadcast(CurtainAlpha, EHalloramaWarpPhase::WarpingIn);
	}
}

void UHalloramaSkyWarpSubsystem::SetDependenciesForTest(
	UHalloramaWorldStateSubsystem* InWS,
	UHalloramaSaveSubsystem* InSS,
	UHalloramaFogControllerComponent* InFC,
	TSharedPtr<FHalloramaTraceLogger> InLogger,
	UHalloramaDeadlineSubsystem* InDL
)
{
	WorldStateOverride = InWS;
	SaveSubsystemOverride = InSS;
	FogControllerOverride = InFC;
	DeadlineOverride = InDL;
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

UHalloramaDeadlineSubsystem* UHalloramaSkyWarpSubsystem::ResolveDeadlineSubsystem() const
{
	if (UHalloramaDeadlineSubsystem* Override = DeadlineOverride.Get())
	{
		return Override;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		return GI->GetSubsystem<UHalloramaDeadlineSubsystem>();
	}
	return nullptr;
}

UHalloramaSaveSubsystem* UHalloramaSkyWarpSubsystem::ResolveSaveSubsystem() const
{
	if (UHalloramaSaveSubsystem* Override = SaveSubsystemOverride.Get())
	{
		return Override;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		return GI->GetSubsystem<UHalloramaSaveSubsystem>();
	}
	return nullptr;
}

UHalloramaFogControllerComponent* UHalloramaSkyWarpSubsystem::ResolveFogController() const
{
	if (UHalloramaFogControllerComponent* Override = FogControllerOverride.Get())
	{
		return Override;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		if (UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>())
		{
			return DB->GetFogController();
		}
	}
	return nullptr;
}

bool UHalloramaSkyWarpSubsystem::BeginWarp(
	const FString& InTargetDistrictId,
	float DurationSec,
	const FVector& CurrentLocation,
	const FRotator& CurrentRotation
)
{
	if (CurrentPhase != EHalloramaWarpPhase::Idle)
	{
		return false;
	}

	const FString UpperTarget = InTargetDistrictId.TrimStartAndEnd().ToUpper();
	UHalloramaFogControllerComponent* FC = ResolveFogController();
	if (FC && !FC->GetDistrictDefinition(UpperTarget))
	{
		return false;
	}

	UHalloramaSaveSubsystem* SS = ResolveSaveSubsystem();
	PreWarpDistrictId = SS ? SS->GetCurrentDistrictId() : (FC ? FC->GetCurrentDistrictId() : TEXT("D01"));
	PreWarpLocation = CurrentLocation;
	PreWarpRotation = CurrentRotation;
	TargetDistrictId = UpperTarget;
	ActiveDurationSec = FMath::Clamp(DurationSec, 0.5f, 1.5f);
	CurrentPhase = EHalloramaWarpPhase::WarpingOut;

	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("from_district"), PreWarpDistrictId);
		Payload->SetStringField(TEXT("to_district"), TargetDistrictId);
		Payload->SetNumberField(TEXT("duration_sec"), ActiveDurationSec);
		TraceLogger->LogEvent(TEXT("sky_warp_started"), Payload);
	}

	OnWarpCurtainChanged.Broadcast(1.0f, CurrentPhase);
	OnWarpAudioCue.Broadcast(TEXT("warp_wind_in"));

	if (UWorld* World = GetWorld())
	{
		const float HalfTime = ActiveDurationSec * 0.5f;
		World->GetTimerManager().SetTimer(
			WarpTimerHandle,
			this,
			&UHalloramaSkyWarpSubsystem::AdvanceToTransition,
			HalfTime,
			false
		);
	}
	return true;
}

void UHalloramaSkyWarpSubsystem::AdvanceToTransition()
{
	CurrentPhase = EHalloramaWarpPhase::Transitioning;
	OnWarpCurtainChanged.Broadcast(1.0f, CurrentPhase);

	// Preserve WorldState completely — update active district, fog subscription, and T_m warp elapsed.
	if (UHalloramaDeadlineSubsystem* DL = ResolveDeadlineSubsystem())
	{
		DL->NotifyTeleportWarpElapsed(ActiveDurationSec);
	}
	if (UHalloramaFogControllerComponent* FC = ResolveFogController())
	{
		FString Err;
		FC->ClearManualFogOverride();
		FC->SetDistrict(TargetDistrictId, Err);
	}
	if (UHalloramaSaveSubsystem* SS = ResolveSaveSubsystem())
	{
		SS->SetCurrentDistrictId(TargetDistrictId);
	}

	AdvanceToWarpingIn();
}

void UHalloramaSkyWarpSubsystem::AdvanceToWarpingIn()
{
	CurrentPhase = EHalloramaWarpPhase::WarpingIn;
	OnWarpCurtainChanged.Broadcast(0.5f, CurrentPhase);
	OnWarpAudioCue.Broadcast(TEXT("warp_chime_arrive"));

	if (UWorld* World = GetWorld())
	{
		const float HalfTime = ActiveDurationSec * 0.5f;
		World->GetTimerManager().SetTimer(
			WarpTimerHandle,
			this,
			&UHalloramaSkyWarpSubsystem::FinishWarp,
			HalfTime,
			false
		);
	}
	else
	{
		FinishWarp();
	}
}

void UHalloramaSkyWarpSubsystem::FinishWarp()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WarpTimerHandle);
	}
	CurrentPhase = EHalloramaWarpPhase::Idle;
	CurtainAlpha = 0.0f;
	OnWarpCurtainChanged.Broadcast(0.0f, CurrentPhase);

	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("from_district"), PreWarpDistrictId);
		Payload->SetStringField(TEXT("to_district"), TargetDistrictId);
		TraceLogger->LogEvent(TEXT("sky_warp_completed"), Payload);
	}

	if (bOpenLevelOnComplete && IsLiveGameplayWorld())
	{
		const FString MapPath = GetMapPathForDistrict(TargetDistrictId);
		if (!MapPath.IsEmpty())
		{
			if (UWorld* World = GetWorld())
			{
				UGameplayStatics::OpenLevel(World, FName(*MapPath));
			}
		}
	}
}

void UHalloramaSkyWarpSubsystem::CompleteWarpImmediatelyForTest()
{
	if (CurrentPhase == EHalloramaWarpPhase::Idle)
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WarpTimerHandle);
	}
	if (CurrentPhase == EHalloramaWarpPhase::WarpingOut)
	{
		AdvanceToTransition();
	}
	if (CurrentPhase != EHalloramaWarpPhase::Idle)
	{
		FinishWarp();
	}
}
