#pragma once

#include "CoreMinimal.h"
#include "ArenaStats.h"
#include "GameFramework/Actor.h"
#include "ArenaEnemy.generated.h"

class UHealthComponent;
class UMaterialInstanceDynamic;
class UPaperFlipbook;
class UPaperFlipbookComponent;
class UPaperSprite;
class USphereComponent;

// Everything every enemy type shares: body, health, hit flash, hover outline.
// Each type (APyroEnemy, ...) adds its own movement and attacks in Tick.
UCLASS(Abstract)
class PROJECT_RIOT_API AArenaEnemy : public AActor
{
	GENERATED_BODY()

public:
	AArenaEnemy();

	virtual void Tick(float DeltaTime) override;

	// Source is the spell that hit (a chain throw, a Q burst), for combo scoring.
	// Direction is where the weapon was travelling, for knockback (see UArenaFeel).
	bool ReceiveDamage(float Amount, EDamageType Type, const UObject* Source = nullptr, const FVector& Direction = FVector::ZeroVector);
	// Combat feel: turn white for a moment, squash, and slide back.
	void ReactToHit(const FVector& Direction, float KnockDistance, double WhiteSeconds);
	const FVector& GetLastHitDirection() const { return LastHitDirection; }
	UPaperSprite* GetCurrentSprite() const;
	// The color for pieces of its sprite drawn on the HUD, which can't use the palette swap.
	FLinearColor GetPieceTint() const;
	float GetRadius() const;
	void SetHovered(bool bHovered);
	UPaperSprite* GetIcon() const;

protected:
	virtual void BeginPlay() override;
	virtual void Die();
	// False while something would look wrong if it slid (a Cleric holding a beam).
	virtual bool CanBeKnocked() const { return true; }
	bool IsKnocked() const { return KnockAge < KnockSeconds; }

	APawn* GetPlayer() const;
	void FaceToward(double DirectionX);
	// Every enemy moves through this, so none can leave the arena.
	void MoveWithinArena(const FVector& Offset);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<USphereComponent> Collision;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UPaperFlipbookComponent> Body;

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UHealthComponent> Health;

	// This run's theme skin for this enemy type, if any (set in BeginPlay).
	const struct FEnemySkin* Skin = nullptr;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	TObjectPtr<UPaperFlipbook> BodyAnim;

	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	FLinearColor Tint = FLinearColor::White;

	// Health, damage, resistances and speed. Each enemy type sets its own in its constructor.
	UPROPERTY(EditDefaultsOnly, Category = "Enemy")
	FArenaStats Stats;

private:
	void ApplyPalette(bool bWhite);
	void UpdateKnock(float DeltaTime);

	static constexpr float KnockSeconds = 0.22f;
	FVector LastHitDirection = FVector::ZeroVector;
	FVector KnockTravel = FVector::ZeroVector;
	float KnockAge = KnockSeconds;
	double SquashedAt = -1.0;
	double WhiteUntil = -1.0;  // real seconds, so the flash is not stretched by the freeze
	bool bWhite = false;

	UPROPERTY()
	TObjectPtr<UMaterialInstanceDynamic> BodyMaterial;

	TWeakObjectPtr<const UObject> LastHitBy;
};
