#include "HalloramaEditorMapUtils.h"
#include "Engine/Level.h"
#include "Engine/World.h"

bool UHalloramaEditorMapUtils::SetLevelUseExternalActors(UWorld* World, bool bEnable)
{
	if (!World)
	{
		return false;
	}
	ULevel* PersistentLevel = World->PersistentLevel;
	if (!PersistentLevel)
	{
		return false;
	}
	PersistentLevel->SetUseExternalActors(bEnable);
	PersistentLevel->MarkPackageDirty();
	return PersistentLevel->IsUsingExternalActors() == bEnable;
}

bool UHalloramaEditorMapUtils::IsLevelUsingExternalActors(UWorld* World)
{
	if (!World || !World->PersistentLevel)
	{
		return false;
	}
	return World->PersistentLevel->IsUsingExternalActors();
}
