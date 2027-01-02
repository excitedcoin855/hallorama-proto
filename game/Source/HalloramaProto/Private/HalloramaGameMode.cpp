#include "HalloramaGameMode.h"
#include "HalloramaCharacter.h"
#include "HalloramaPlayerController.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaHUDSubsystem.h"
#include "HalloramaDevBarSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

AHalloramaGameMode::AHalloramaGameMode()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
	DefaultPawnClass = AHalloramaCharacter::StaticClass();
	PlayerControllerClass = AHalloramaPlayerController::StaticClass();
}

FString AHalloramaGameMode::InferDistrictIdFromMapName(const FString& MapName)
{
	for (int32 i = 1; i <= 12; ++i)
	{
		const FString Token = FString::Printf(TEXT("D%02d"), i);
		if (MapName.Contains(Token, ESearchCase::IgnoreCase))
		{
			return Token;
		}
	}
	return FString();
}

void AHalloramaGameMode::StartPlay()
{
	Super::StartPlay();

	UWorld* World = GetWorld();
	UGameInstance* GI = GetGameInstance();
	if (!World || !GI)
	{
		return;
	}

	const FString InferredDistrict = InferDistrictIdFromMapName(World->GetMapName());
	UHalloramaSaveSubsystem* SS = GI->GetSubsystem<UHalloramaSaveSubsystem>();
	if (!InferredDistrict.IsEmpty() && SS)
	{
		SS->SetCurrentDistrictId(InferredDistrict);
	}

	EHalloramaFogMood ActiveFog = EHalloramaFogMood::CalmMist;
	if (UHalloramaDevBarSubsystem* DB = GI->GetSubsystem<UHalloramaDevBarSubsystem>())
	{
		if (UHalloramaFogControllerComponent* FC = DB->GetFogController())
		{
			if (!InferredDistrict.IsEmpty())
			{
				FString Err;
				FC->SetDistrict(InferredDistrict, Err);
			}
			ActiveFog = FC->GetEffectiveFogMood();
		}
	}

	if (SS)
	{
		FVector RestoreLoc;
		FRotator RestoreRot;
		if (SS->ConsumePendingRestoreTransform(RestoreLoc, RestoreRot))
		{
			if (APlayerController* PC = World->GetFirstPlayerController())
			{
				if (APawn* P = PC->GetPawn())
				{
					P->SetActorLocationAndRotation(RestoreLoc, RestoreRot, false, nullptr, ETeleportType::TeleportPhysics);
					PC->SetControlRotation(RestoreRot);
				}
			}
		}
	}

	if (UHalloramaHUDSubsystem* HUD = GI->GetSubsystem<UHalloramaHUDSubsystem>())
	{
		HUD->SetDistrictInfo(InferredDistrict.IsEmpty() ? (SS ? SS->GetCurrentDistrictId() : TEXT("D01")) : InferredDistrict, ActiveFog);
	}

	if (UHalloramaSkyWarpSubsystem* SW = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>())
	{
		SW->PlayArrivalFadeIn();
	}
}
