#include "ArenaEnemy.h"

#include "ArenaArt.h"
#include "ArenaFeel.h"
#include "ArenaGameMode.h"
#include "ArenaTheme.h"
#include "Components/SphereComponent.h"
#include "HealthComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PaperFlipbook.h"
#include "PaperFlipbookComponent.h"

namespace
{
	constexpr float EnemyDepth = 8.f;
	const FLinearColor HitFlash(1.f, 0.35f, 0.35f);
	// "Squash the enemy 34% on the hit" (Top-Down Slash 2, #5).
	constexpr float HitSquash = 0.34f;
}

AArenaEnemy::AArenaEnemy()
{
	PrimaryActorTick.bCanEverTick = true;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(26.f);
	Collision->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	SetRootComponent(Collision);

	Body = CreateDefaultSubobject<UPaperFlipbookComponent>(TEXT("Body"));
	Body->SetupAttachment(Collision);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeScale3D(FVector(ArenaArt::PixelScale));

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));

	Stats.MaxHealth = 30.f;
	Stats.AttackDamage = 10.f;
	Stats.MoveSpeed = 140.f;
}

void AArenaEnemy::BeginPlay()
{
	Health->SetMaxHealth(Stats.MaxHealth);
	Super::BeginPlay();

	FVector Start = GetActorLocation();
	Start.Y = EnemyDepth;
	SetActorLocation(Start);

	const AArenaGameMode* GameMode = GetWorld()->GetAuthGameMode<AArenaGameMode>();
	Skin = GameMode ? GameMode->GetTheme().FindSkin(GetClass()) : nullptr;
	if (Skin && Skin->Anim)
	{
		BodyAnim = Skin->Anim;
	}

	Body->SetFlipbook(BodyAnim);
	Body->SetSpriteColor(Tint);
	BodyMaterial = Body->CreateDynamicMaterialInstance(0);
	ApplyPalette(false);

	Health->OnDepleted.AddUObject(this, &AArenaEnemy::Die);
}

void AArenaEnemy::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);
	const bool bWantWhite = GetWorld()->GetRealTimeSeconds() < WhiteUntil;
	if (bWantWhite != bWhite)
	{
		bWhite = bWantWhite;
		ApplyPalette(bWhite);
	}
	Body->SetSpriteColor(bWhite ? FLinearColor::White : Health->IsInvulnerable() ? HitFlash : Tint);
	UpdateKnock(DeltaTime);
}

void AArenaEnemy::ApplyPalette(bool bAllWhite)
{
	if (!BodyMaterial)
	{
		return;
	}
	// A palette swap from white to white turns the whole sprite white, with no new material.
	BodyMaterial->SetVectorParameterValue(ArenaArt::PaletteShadowParam, bAllWhite ? FLinearColor::White : Skin ? Skin->Shadow : FLinearColor::Black);
	BodyMaterial->SetVectorParameterValue(ArenaArt::PaletteLightParam, bAllWhite || !Skin ? FLinearColor::White : Skin->Light);
	BodyMaterial->SetScalarParameterValue(ArenaArt::PaletteStrengthParam, bAllWhite ? 1.f : Skin ? Skin->Strength : 0.f);
}

void AArenaEnemy::ReactToHit(const FVector& Direction, float KnockDistance, double WhiteSeconds)
{
	if (ArenaFeel::Flash())
	{
		WhiteUntil = GetWorld()->GetRealTimeSeconds() + WhiteSeconds;
	}
	if (ArenaFeel::Squash())
	{
		SquashedAt = GetWorld()->GetTimeSeconds();
	}
	if (ArenaFeel::Knockback() && CanBeKnocked() && !Direction.IsNearlyZero())
	{
		KnockTravel = Direction * KnockDistance;
		KnockAge = 0.f;
	}
}

void AArenaEnemy::UpdateKnock(float DeltaTime)
{
	if (!IsKnocked())
	{
		return;
	}
	// Fast at first, then slowing to a stop.
	auto Travelled = [](float Age) { return 1.f - FMath::Square(1.f - Age / KnockSeconds); };
	const float Before = Travelled(KnockAge);
	KnockAge = FMath::Min(KnockAge + DeltaTime, KnockSeconds);
	MoveWithinArena(KnockTravel * (Travelled(KnockAge) - Before));
}

bool AArenaEnemy::ReceiveDamage(float Amount, EDamageType Type, const UObject* Source, const FVector& Direction)
{
	// A hit that doesn't land leaves the last one's record alone.
	if (Health->IsDead() || Health->IsInvulnerable())
	{
		return false;
	}
	LastHitBy = Source;
	LastHitDirection = Direction;
	const float Damage = Stats.Mitigate(Amount, Type);
	// The hit is reported before the kill, so the freeze it starts comes first.
	if (UArenaFeel* Feel = UArenaFeel::Get(this))
	{
		Feel->OnEnemyHit(*this, Damage, Type, Direction, Source, Damage >= Health->GetHealth());
	}
	return Health->ApplyDamage(Damage);
}

UPaperSprite* AArenaEnemy::GetCurrentSprite() const
{
	UPaperFlipbook* Book = Body->GetFlipbook();
	return Book ? Book->GetSpriteAtTime(Body->GetPlaybackPosition()) : nullptr;
}

FLinearColor AArenaEnemy::GetPieceTint() const
{
	return Skin ? FMath::Lerp(FLinearColor::White, Skin->Light, Skin->Strength) : Tint;
}

float AArenaEnemy::GetRadius() const
{
	return Collision->GetScaledSphereRadius();
}

void AArenaEnemy::SetHovered(bool bHovered)
{
	if (BodyMaterial)
	{
		BodyMaterial->SetVectorParameterValue(ArenaArt::OutlineParam, bHovered ? ArenaArt::HoverOutline : FLinearColor::Transparent);
	}
}

UPaperSprite* AArenaEnemy::GetIcon() const
{
	return BodyAnim ? BodyAnim->GetSpriteAtFrame(0) : nullptr;
}

APawn* AArenaEnemy::GetPlayer() const
{
	return UGameplayStatics::GetPlayerPawn(this, 0);
}

void AArenaEnemy::FaceToward(double DirectionX)
{
	const float Facing = DirectionX < 0.0 ? -1.f : 1.f;
	const float Squash = SquashedAt < 0.0 ? 0.f : ArenaFeel::SquashAmount(GetWorld()->GetTimeSeconds() - SquashedAt, HitSquash);
	Body->SetRelativeScale3D(FVector(Facing * ArenaArt::PixelScale * (1.f + Squash), ArenaArt::PixelScale, ArenaArt::PixelScale * (1.f - Squash)));
}

void AArenaEnemy::MoveWithinArena(const FVector& Offset)
{
	const double Limit = ArenaArt::ArenaHalfSize - ArenaArt::WallThickness - GetRadius();
	FVector Location = GetActorLocation() + Offset;
	Location.X = FMath::Clamp(Location.X, -Limit, Limit);
	Location.Z = FMath::Clamp(Location.Z, -Limit, Limit);
	SetActorLocation(Location);
}

void AArenaEnemy::Die()
{
	if (AArenaGameMode* GameMode = GetWorld()->GetAuthGameMode<AArenaGameMode>())
	{
		GameMode->OnEnemyKilled(*this, LastHitBy.Get());
	}
	Destroy();
}
