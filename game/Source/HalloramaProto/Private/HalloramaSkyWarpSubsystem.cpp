#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaDevBarSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

void UHalloramaSkyWarpSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	TraceLogger = FHalloramaTraceLogger::GetDefault();
}

void UHalloramaSkyWarpSubsystem::Deinitialize()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(WarpTimerHandle);
	}
	CurrentPhase = EHalloramaWarpPhase::Idle;
	Super::Deinitialize();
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
	OnWarpCurtainChanged.Broadcast(0.0f, CurrentPhase);

	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("from_district"), PreWarpDistrictId);
		Payload->SetStringField(TEXT("to_district"), TargetDistrictId);
		TraceLogger->LogEvent(TEXT("sky_warp_completed"), Payload);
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
