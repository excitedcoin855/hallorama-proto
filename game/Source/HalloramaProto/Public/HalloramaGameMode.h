#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "HalloramaGameMode.generated.h"

/**
 * Default playable GameMode wiring AHalloramaCharacter + AHalloramaPlayerController.
 * Syncs district ID, fog mood, HUD badge, and arrival curtain fade cleanly on StartPlay().
 */
UCLASS()
class HALLORAMAPROTO_API AHalloramaGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AHalloramaGameMode();

	virtual void StartPlay() override;

private:
	static FString InferDistrictIdFromMapName(const FString& MapName);
};
