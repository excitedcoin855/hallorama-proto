#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "HalloramaEditorMapUtils.generated.h"

/**
 * Editor-only Blueprint/Python helper exposing ULevel::SetUseExternalActors for OFPA maps.
 */
UCLASS()
class HALLORAMAPROTOEDITOR_API UHalloramaEditorMapUtils : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category = "Hallorama|Editor")
	static bool SetLevelUseExternalActors(UWorld* World, bool bEnable);

	UFUNCTION(BlueprintCallable, Category = "Hallorama|Editor")
	static bool IsLevelUsingExternalActors(UWorld* World);
};
