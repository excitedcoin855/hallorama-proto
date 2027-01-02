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
#include "Misc/Paths.h"

AHalloramaGameMode::AHalloramaGameMode()
{
	PrimaryActorTick.bCanEverTick = false;
	PrimaryActorTick.bStartWithTickEnabled = false;
	DefaultPawnClass = AHalloramaCharacter::StaticClass();
	PlayerControllerClass = AHalloramaPlayerController::StaticClass();
}

FString AHalloramaGameMode::InferDistrictIdFromMapName(const FString& MapName)
{
	// Generalize across cartridges: match L_<Letter><01..99> (e.g. L_D01_Foundry, L_Q01_Threshold)
	const FString Clean = FPaths::GetCleanFilename(MapName);
	for (int32 i = 0; i + 4 < Clean.Len(); ++i)
	{
		if (Clean[i] == TEXT('L') && Clean[i + 1] == TEXT('_') &&
			FChar::IsAlpha(Clean[i + 2]) &&
			FChar::IsDigit(Clean[i + 3]) && FChar::IsDigit(Clean[i + 4]))
		{
			const bool bBoundary = (i + 5 >= Clean.Len()) || !FChar::IsDigit(Clean[i + 5]);
			if (bBoundary)
			{
				const FString Token = Clean.Mid(i + 2, 3).ToUpper();
				if (!Token.EndsWith(TEXT("00")))
				{
					return Token;
				}
			}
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
