#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "HalloramaAttributeSet.generated.h"

#define ATTRIBUTE_ACCESSORS(ClassName, PropertyName) \
	GAMEPLAYATTRIBUTE_PROPERTY_GETTER(ClassName, PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_GETTER(PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_SETTER(PropertyName) \
	GAMEPLAYATTRIBUTE_VALUE_INITTER(PropertyName)

DECLARE_MULTICAST_DELEGATE_FourParams(
	FOnHalloramaResourceSnapshotChanged,
	float /*Stamina*/,
	float /*MaxStamina*/,
	float /*Focus*/,
	float /*MaxFocus*/
);

/**
 * Unified GAS AttributeSet for gadgets, spells, stamina, and stealth perception metrics.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaAttributeSet : public UAttributeSet
{
	GENERATED_BODY()

public:
	UHalloramaAttributeSet();

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData Health;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, Health)

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData MaxHealth;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, MaxHealth)

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData Stamina;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, Stamina)

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData MaxStamina;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, MaxStamina)

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData Focus;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, Focus)

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData MaxFocus;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, MaxFocus)

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData NoiseLevel;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, NoiseLevel)

	UPROPERTY(BlueprintReadOnly, Category = "Hallorama|Attributes")
	FGameplayAttributeData Visibility;
	ATTRIBUTE_ACCESSORS(UHalloramaAttributeSet, Visibility)

	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;

	FOnHalloramaResourceSnapshotChanged OnResourceSnapshotChanged;
};
