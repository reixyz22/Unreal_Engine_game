#include "ArenaPlayerPawn.h"

#include "ArenaArt.h"
#include "ArenaChainBall.h"
#include "ArenaEnemy.h"
#include "ArenaFeel.h"
#include "ArenaGameMode.h"
#include "ArenaSession.h"
#include "ArenaShop.h"
#include "ArenaShockwave.h"
#include "ArenaTheme.h"
#include "StoryProp.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Camera/CameraComponent.h"
#include "Components/SphereComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "EngineUtils.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/PlayerController.h"
#include "HealthComponent.h"
#include "InputActionValue.h"
#include "Kismet/GameplayStatics.h"
#include "PaperFlipbook.h"
#include "PaperFlipbookComponent.h"
#include "PaperSpriteComponent.h"
#include "StoryScene.h"

namespace
{
	constexpr float PlayerDepth = 10.f;
	constexpr float ChainDepth = 16.f;
	constexpr float CameraDistance = 1000.f;
	constexpr float BlinkPeriod = 0.1f;
	constexpr double ArriveDistance = 10.0;
	// "Squash the hero 25% and wobble" (Taking Damage 2, #3).
	constexpr float HurtSquash = 0.25f;
	// Where her hand sits in the strike frames, in sprite pixels from the centre.
	const FVector HandOffset(6.f, 1.f, -4.f);
	// The guitar rides on her back, and swings to her front while she strums.
	const FVector GuitarOnBack(-3.f, -0.5f, -1.f);
	const FVector GuitarInFront(3.f, 0.5f, -3.f);

	// One grade over every art pack so they read as one game (DECISIONS.md 008).
	void ApplyArenaLook(FPostProcessSettings& Post)
	{
		Post.bOverride_BloomIntensity = true;
		Post.BloomIntensity = 1.4f;
		Post.bOverride_BloomThreshold = true;
		Post.BloomThreshold = 0.55f;
		Post.bOverride_VignetteIntensity = true;
		Post.VignetteIntensity = 0.7f;
		Post.bOverride_ColorSaturation = true;
		Post.ColorSaturation = FVector4(0.9, 0.9, 0.9, 1.0);
		Post.bOverride_ColorContrast = true;
		Post.ColorContrast = FVector4(1.1, 1.1, 1.1, 1.0);
		Post.bOverride_SceneColorTint = true;
		Post.SceneColorTint = FLinearColor(0.96f, 0.92f, 1.f);
	}
}

AArenaPlayerPawn::AArenaPlayerPawn()
{
	PrimaryActorTick.bCanEverTick = true;

	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(28.f);
	Collision->SetCollisionProfileName(TEXT("OverlapAllDynamic"));
	SetRootComponent(Collision);

	Body = CreateDefaultSubobject<UPaperFlipbookComponent>(TEXT("Body"));
	Body->SetupAttachment(Collision);
	Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Body->SetRelativeScale3D(FVector(ArenaArt::PixelScale));

	HeldFlail = CreateDefaultSubobject<UPaperSpriteComponent>(TEXT("HeldFlail"));
	HeldFlail->SetupAttachment(Body);
	HeldFlail->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	HeldFlail->SetRelativeLocation(HandOffset);
	HeldFlail->SetRelativeScale3D(FVector(ArenaArt::FlailScale));
	HeldFlail->SetVisibility(false);

	Guitar = CreateDefaultSubobject<UPaperSpriteComponent>(TEXT("Guitar"));
	Guitar->SetupAttachment(Body);
	Guitar->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Guitar->SetRelativeLocation(GuitarOnBack);

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(Collision);
	Camera->SetRelativeLocation(FVector(0.f, CameraDistance, 0.f));
	Camera->SetUsingAbsoluteRotation(true);
	Camera->SetRelativeRotation(FRotator(0.f, -90.f, 0.f));
	Camera->SetProjectionMode(ECameraProjectionMode::Orthographic);
	ApplyArenaLook(Camera->PostProcessSettings);

	Health = CreateDefaultSubobject<UHealthComponent>(TEXT("Health"));

	BaseStats.MaxHealth = 100.f;
	BaseStats.AttackDamage = 16.f;
	BaseStats.AbilityPower = 16.f;
	BaseStats.MoveSpeed = 400.f;
}

void AArenaPlayerPawn::BeginPlay()
{
	// Health reads its max when it begins play, so stats come first.
	RefreshStats();
	Super::BeginPlay();

	FVector Start = GetActorLocation();
	Start.Y = PlayerDepth;
	SetActorLocation(Start);

	Camera->SetOrthoWidth(CameraViewWidth);
	// Fog takes the run's theme colors; Nikki herself is never themed.
	Fog = FogMaterial ? UMaterialInstanceDynamic::Create(FogMaterial, this) : nullptr;
	if (Fog)
	{
		if (const AArenaGameMode* GameMode = GetWorld()->GetAuthGameMode<AArenaGameMode>())
		{
			Fog->SetVectorParameterValue(ArenaArt::FogColorParam, GameMode->GetTheme().FogColor);
			Fog->SetScalarParameterValue(ArenaArt::FogDensityParam, GameMode->GetTheme().FogDensity);
		}
		// Fog belongs to combat stages; the hut and the village are clear.
		const AArenaGameMode* Mode = GetWorld()->GetAuthGameMode<AArenaGameMode>();
		bFogEnabled = Mode && Mode->IsCombatStage();
		Camera->PostProcessSettings.AddBlendable(Fog, bFogEnabled ? 1.f : 0.f);
	}
	Body->SetFlipbook(IdleAnim);
	Body->SetSpriteColor(BodyTint);
	HeldFlail->SetSprite(FlailHandleSprite);
	Guitar->SetSprite(GuitarSprite);
	Guitar->SetVisibility(HasSpecial() && !IsInPyjamas());

	Health->OnDepleted.AddUObject(this, &AArenaPlayerPawn::Die);
}

void AArenaPlayerPawn::NotifyControllerChanged()
{
	Super::NotifyControllerChanged();

	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (!PlayerController)
	{
		return;
	}

	PlayerController->bShowMouseCursor = true;
	FInputModeGameAndUI InputMode;
	InputMode.SetHideCursorDuringCapture(false);
	PlayerController->SetInputMode(InputMode);

	if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
	{
		Viewport->SetHardwareCursor(EMouseCursor::Default, PointerCursor, FVector2D::ZeroVector);
		Viewport->SetHardwareCursor(EMouseCursor::Crosshairs, AttackCursor, FVector2D::ZeroVector);
	}

	if (InputMapping)
	{
		if (UEnhancedInputLocalPlayerSubsystem* Subsystem =
			ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(PlayerController->GetLocalPlayer()))
		{
			Subsystem->AddMappingContext(InputMapping, 0);
		}
	}
}

void AArenaPlayerPawn::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
	Super::SetupPlayerInputComponent(PlayerInputComponent);

	UEnhancedInputComponent* Input = Cast<UEnhancedInputComponent>(PlayerInputComponent);
	if (Input && MoveAction)
	{
		Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &AArenaPlayerPawn::Move);
		Input->BindAction(MoveAction, ETriggerEvent::Completed, this, &AArenaPlayerPawn::StopMove);
	}
}

void AArenaPlayerPawn::Move(const FInputActionValue& Value)
{
	MoveInput = Value.Get<FVector2D>();
	MoveTarget.Reset();
	BufferedAuto.Reset();
}

void AArenaPlayerPawn::StopMove()
{
	MoveInput = FVector2D::ZeroVector;
}

void AArenaPlayerPawn::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	if (Health->IsDead())
	{
		return;
	}

	const AArenaGameMode* GameMode = GetWorld()->GetAuthGameMode<AArenaGameMode>();
	if (AStoryScene* Scene = GameMode ? GameMode->GetScene() : nullptr)
	{
		TickStoryScene(*Scene);
		return;
	}
	if (GameMode && !GameMode->IsCombatStage())
	{
		return;
	}

	UpdateHover();
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (PlayerController && !IsRooted())
	{
		if (PlayerController->WasInputKeyJustPressed(EKeys::RightMouseButton))
		{
			HandleRightClick();
		}
		HandleSpecialKeys(*PlayerController);
	}
	UpdateSpecial();
	UpdateMovement(DeltaTime);
	UpdateGuitar();
	UpdateBlink();
}

void AArenaPlayerPawn::TickStoryScene(AStoryScene& Scene)
{
	// No combat here: walk around, use whatever she is standing next to, and throw at mace targets.
	// No guitar and no shop outfit over the pyjamas; both come back when she dresses.
	const bool bPyjamas = IsInPyjamas();
	Guitar->SetVisibility(HasSpecial() && !bPyjamas);
	Body->SetSpriteColor(bPyjamas ? FLinearColor::White : BodyTint);
	FVector Cursor;
	AStoryProp* MaceTarget = GetCursorWorldLocation(Cursor) ? Scene.FindMaceTargetAt(Cursor) : nullptr;
	APlayerController* PlayerController = Cast<APlayerController>(GetController());
	if (PlayerController)
	{
		PlayerController->CurrentMouseCursor = MaceTarget ? EMouseCursor::Crosshairs : EMouseCursor::Default;
	}
	const bool bRightClick = PlayerController && PlayerController->WasInputKeyJustPressed(EKeys::RightMouseButton);
	if (bRightClick && MaceTarget)
	{
		ThrowChainAtProp(MaceTarget);
	}
	else if (PlayerController && (bRightClick || PlayerController->WasInputKeyJustPressed(EKeys::E)) && Scene.UseFocusProp())
	{
		PlayStrike();
		UArenaSession::PlaySfx(this, ThrowSound);
	}

	const FVector2D Direction = Scene.BlocksMovement() ? FVector2D::ZeroVector : MoveInput.GetClampedToMaxSize(1.0);
	const FVector From = GetActorLocation();
	const FVector Wanted = From + FVector(Direction.X, 0.0, Direction.Y) * Stats.MoveSpeed * GetWorld()->GetDeltaSeconds();
	SetActorLocation(Scene.ResolveMove(From, Wanted, Collision->GetScaledSphereRadius()));
	UpdateAnimation(Direction);
}

UPaperFlipbook* AArenaPlayerPawn::Outfit(UPaperFlipbook* Normal, UPaperFlipbook* Pyjama) const
{
	return IsInPyjamas() && Pyjama ? Pyjama : Normal;
}

bool AArenaPlayerPawn::IsInPyjamas() const
{
	const UArenaSession* Session = UArenaSession::Get(this);
	return Session && Session->Scene == EArenaScene::Hut && !Session->bDressed;
}

void AArenaPlayerPawn::RefreshStats()
{
	// Base stats plus everything bought at the stall.
	Stats = BaseStats;
	if (const UArenaSession* Session = UArenaSession::Get(this))
	{
		Stats.Add(ArenaShop::TotalBonus(*Session), 1);
	}
	Health->SetMaxHealth(Stats.MaxHealth);
	Guitar->SetVisibility(HasSpecial() && !IsInPyjamas());
	if (const UArenaSession* Session = UArenaSession::Get(this))
	{
		BodyTint = ArenaShop::OutfitTint(*Session);
		Body->SetSpriteColor(BodyTint);
	}
}

bool AArenaPlayerPawn::HasSpecial() const
{
	const UArenaSession* Session = UArenaSession::Get(this);
	return Session && Session->Owns(ArenaShop::Guitar);
}

void AArenaPlayerPawn::HandleSpecialKeys(const APlayerController& PlayerController)
{
	if (PlayerController.WasInputKeyJustPressed(EKeys::Q))
	{
		CastSpecial();
	}
}

void AArenaPlayerPawn::UpdateHover()
{
	FVector Cursor;
	AArenaEnemy* Enemy = GetCursorWorldLocation(Cursor) ? FindEnemyNear(Cursor) : nullptr;
	if (Enemy != HoveredEnemy.Get())
	{
		if (HoveredEnemy.IsValid())
		{
			HoveredEnemy->SetHovered(false);
		}
		if (Enemy)
		{
			Enemy->SetHovered(true);
		}
		HoveredEnemy = Enemy;
	}

	// Set every frame: a hovered enemy can die, which would otherwise leave the sword cursor up.
	if (APlayerController* PlayerController = Cast<APlayerController>(GetController()))
	{
		PlayerController->CurrentMouseCursor = Enemy ? EMouseCursor::Crosshairs : EMouseCursor::Default;
	}
}

void AArenaPlayerPawn::HandleRightClick()
{
	MoveTarget.Reset();
	BufferedAuto.Reset();

	AArenaEnemy* Enemy = HoveredEnemy.Get();
	if (!Enemy)
	{
		FVector Cursor;
		if (bClickToMove && GetCursorWorldLocation(Cursor))
		{
			MoveTarget = Cursor;
		}
		return;
	}

	FVector ToEnemy = Enemy->GetActorLocation() - GetActorLocation();
	ToEnemy.Y = 0.0;
	const double Gap = ToEnemy.Size() - AutoRange;
	if (Gap <= 0.0)
	{
		ThrowChainAt(Enemy);
		return;
	}
	if (!bClickToMove)
	{
		return;
	}

	// Out of range: walk to where it was in range, then fire (DECISIONS.md 006).
	MoveTarget = GetActorLocation() + ToEnemy.GetSafeNormal() * (Gap + ArriveDistance);
	BufferedAuto = Enemy;
}

void AArenaPlayerPawn::UpdateMovement(float DeltaTime)
{
	const FVector2D Direction = IsRooted() ? FVector2D::ZeroVector : ComputeMoveDirection();

	FVector Location = GetActorLocation();
	Location.X += Direction.X * Stats.MoveSpeed * DeltaTime;
	Location.Z += Direction.Y * Stats.MoveSpeed * DeltaTime;

	const double Limit = ArenaArt::ArenaHalfSize - ArenaArt::WallThickness - Collision->GetScaledSphereRadius();
	Location.X = FMath::Clamp(Location.X, -Limit, Limit);
	Location.Z = FMath::Clamp(Location.Z, -Limit, Limit);

	SetActorLocation(Location);
	UpdateAnimation(Direction);
}

FVector2D AArenaPlayerPawn::ComputeMoveDirection()
{
	if (!MoveInput.IsNearlyZero())
	{
		return MoveInput.GetClampedToMaxSize(1.0);
	}
	if (!MoveTarget.IsSet())
	{
		return FVector2D::ZeroVector;
	}

	const FVector2D ToTarget(MoveTarget->X - GetActorLocation().X, MoveTarget->Z - GetActorLocation().Z);
	if (ToTarget.Size() > ArriveDistance)
	{
		return ToTarget.GetSafeNormal();
	}

	MoveTarget.Reset();
	if (AArenaEnemy* Target = BufferedAuto.Get())
	{
		ThrowChainAt(Target);
	}
	BufferedAuto.Reset();
	return FVector2D::ZeroVector;
}

void AArenaPlayerPawn::ThrowChainAt(AArenaEnemy* Target)
{
	if (bChainOut)
	{
		return;
	}

	FVector SpawnAt = GetActorLocation();
	SpawnAt.Y = ChainDepth;

	if (AArenaChainBall* Ball = GetWorld()->SpawnActor<AArenaChainBall>(SpawnAt, FRotator::ZeroRotator))
	{
		Ball->Throw(this, Target, { ChainBallSprite, ChainLinkSprite, ChainHitSound }, ChainSpeed, Stats.AttackDamage * AutoDamageRatio);
		bChainOut = true;
		PlayStrike();
		UArenaSession::PlaySfx(this, ThrowSound);
	}
}

void AArenaPlayerPawn::ThrowChainAtProp(AStoryProp* Prop)
{
	if (bChainOut)
	{
		return;
	}

	FVector SpawnAt = GetActorLocation();
	SpawnAt.Y = ChainDepth;
	FVector Spot = Prop->GetActorLocation() + FVector(Prop->MaceAim.X, 0.0, Prop->MaceAim.Y);
	Spot.Y = ChainDepth;
	if (Prop->OnMaceThrown)
	{
		Prop->OnMaceThrown();
	}

	if (AArenaChainBall* Ball = GetWorld()->SpawnActor<AArenaChainBall>(SpawnAt, FRotator::ZeroRotator))
	{
		TWeakObjectPtr<AStoryProp> Target = Prop;
		Ball->ThrowAt(this, Spot, { ChainBallSprite, ChainLinkSprite, ChainHitSound }, ChainSpeed, [Target]()
		{
			if (Target.IsValid() && Target->OnMaceHit)
			{
				// Copy first: the callback usually clears itself.
				const TFunction<void()> Hit = Target->OnMaceHit;
				Hit();
			}
		});
		bChainOut = true;
		PlayStrike();
		UArenaSession::PlaySfx(this, ThrowSound);
	}
}

bool AArenaPlayerPawn::GetCursorWorldLocation(FVector& OutLocation) const
{
	const APlayerController* PlayerController = Cast<APlayerController>(GetController());
	FVector Direction;
	return PlayerController && PlayerController->DeprojectMousePositionToWorld(OutLocation, Direction);
}

AArenaEnemy* AArenaPlayerPawn::FindEnemyNear(const FVector& Point) const
{
	AArenaEnemy* Best = nullptr;
	double BestDistance = TNumericLimits<double>::Max();

	for (TActorIterator<AArenaEnemy> It(GetWorld()); It; ++It)
	{
		const FVector EnemyLocation = It->GetActorLocation();
		const double Distance = FVector2D(EnemyLocation.X - Point.X, EnemyLocation.Z - Point.Z).Size();
		if (Distance < It->GetRadius() + ClickRadius && Distance < BestDistance)
		{
			Best = *It;
			BestDistance = Distance;
		}
	}
	return Best;
}

void AArenaPlayerPawn::CastSpecial()
{
	if (!HasSpecial() || Mana < SpecialManaCost)
	{
		return;
	}

	// Root her for the strum: guitar to the front, burst after the wind-up.
	const double Now = GetWorld()->GetTimeSeconds();
	Mana -= SpecialManaCost;
	BurstAt = Now + SpecialWindUp;
	StrumEndsAt = BurstAt + SpecialWindDown;
	bBurstPending = true;
	MoveTarget.Reset();
	BufferedAuto.Reset();
	UArenaSession::PlaySfx(this, StrumSound);
	if (UArenaFeel* Feel = UArenaFeel::Get(this))
	{
		Feel->OnSpecialWindUp(GetActorLocation(), SpecialWindUp);
	}
}

void AArenaPlayerPawn::UpdateSpecial()
{
	if (!bBurstPending || GetWorld()->GetTimeSeconds() < BurstAt)
	{
		return;
	}

	bBurstPending = false;
	if (AArenaShockwave* Shock = GetWorld()->SpawnActor<AArenaShockwave>(GetActorLocation(), FRotator::ZeroRotator))
	{
		Shock->Launch(ShockBurstSprite, Stats.AbilityPower * SpecialDamageRatio, SpecialRadius, SpecialSeconds);
	}
}

void AArenaPlayerPawn::UpdateGuitar()
{
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bStrumming = Now < StrumEndsAt;
	Guitar->SetRelativeLocation(bStrumming ? GuitarInFront : GuitarOnBack);
	Guitar->SetRelativeRotation(FRotator(bStrumming ? FMath::Sin(Now * 40.0) * 12.0 : 0.0, 0.0, 0.0));
}

bool AArenaPlayerPawn::ReceiveStunHit(float Amount, EDamageType Type, float StunSeconds)
{
	if (!ReceiveDamage(Amount, Type))
	{
		return false;
	}
	StunnedUntil = GetWorld()->GetTimeSeconds() + StunSeconds;
	MoveTarget.Reset();
	BufferedAuto.Reset();
	return true;
}

bool AArenaPlayerPawn::IsStunned() const
{
	return GetWorld()->GetTimeSeconds() < StunnedUntil;
}

void AArenaPlayerPawn::SetClickToMove(bool bEnabled)
{
	bClickToMove = bEnabled;
	MoveTarget.Reset();
	BufferedAuto.Reset();
}

void AArenaPlayerPawn::SetFogEnabled(bool bEnabled)
{
	bFogEnabled = bEnabled;
	for (FWeightedBlendable& Blendable : Camera->PostProcessSettings.WeightedBlendables.Array)
	{
		if (Blendable.Object == Fog)
		{
			Blendable.Weight = bEnabled ? 1.f : 0.f;
		}
	}
}

bool AArenaPlayerPawn::IsRooted() const
{
	return IsStunned() || GetWorld()->GetTimeSeconds() < StrumEndsAt;
}

void AArenaPlayerPawn::Heal(float Amount)
{
	Health->Heal(Amount);
}

UPaperSprite* AArenaPlayerPawn::GetPortrait() const
{
	return IdleAnim ? IdleAnim->GetSpriteAtFrame(0) : nullptr;
}

void AArenaPlayerPawn::OnChainReturned()
{
	bChainOut = false;
}

bool AArenaPlayerPawn::ReceiveDamage(float Amount, EDamageType Type)
{
	const float Damage = Stats.Mitigate(Amount, Type);
	if (!Health->ApplyDamage(Damage))
	{
		return false;
	}
	if (ArenaFeel::Squash())
	{
		SquashedAt = GetWorld()->GetTimeSeconds();
	}
	if (UArenaFeel* Feel = UArenaFeel::Get(this))
	{
		Feel->OnHeroHurt(*this, Damage);
	}
	return true;
}

void AArenaPlayerPawn::ApplyCameraFeel(const FVector& Offset, float Zoom)
{
	// Only the change is applied, so other code can move the same camera.
	Camera->AddRelativeLocation(Offset - CameraFeelOffset);
	Camera->SetOrthoWidth(Camera->OrthoWidth * Zoom / CameraFeelZoom);
	CameraFeelOffset = Offset;
	CameraFeelZoom = Zoom;
}

float AArenaPlayerPawn::GetRadius() const
{
	return Collision->GetScaledSphereRadius();
}

FVector AArenaPlayerPawn::GetHandLocation() const
{
	return HeldFlail->GetComponentLocation();
}

void AArenaPlayerPawn::PlayStrike()
{
	UPaperFlipbook* Strike = Outfit(StrikeAnim, PyjamaStrike);
	if (!Strike)
	{
		return;
	}

	Body->SetFlipbook(Strike);
	Body->SetLooping(false);
	Body->PlayFromStart();
	StrikeEndsAt = GetWorld()->GetTimeSeconds() + Strike->GetTotalDuration();
}

void AArenaPlayerPawn::UpdateAnimation(const FVector2D& Direction)
{
	const bool bStriking = GetWorld()->GetTimeSeconds() < StrikeEndsAt;
	HeldFlail->SetVisibility(bStriking);
	if (!bStriking)
	{
		const bool bMoving = !Direction.IsNearlyZero();
		UPaperFlipbook* Wanted = (bMoving && RunAnim) ? Outfit(RunAnim, PyjamaRun) : Outfit(IdleAnim, PyjamaIdle);
		if (Body->GetFlipbook() != Wanted)
		{
			Body->SetFlipbook(Wanted);
			Body->SetLooping(true);
			Body->Play();
		}
	}

	float Facing = Body->GetRelativeScale3D().X < 0.0 ? -1.f : 1.f;
	if (FMath::Abs(Direction.X) > KINDA_SMALL_NUMBER)
	{
		Facing = Direction.X < 0.f ? -1.f : 1.f;
	}
	const float Squash = SquashedAt < 0.0 ? 0.f : ArenaFeel::SquashAmount(GetWorld()->GetTimeSeconds() - SquashedAt, HurtSquash);
	Body->SetRelativeScale3D(FVector(Facing * ArenaArt::PixelScale * (1.f + Squash), ArenaArt::PixelScale, ArenaArt::PixelScale * (1.f - Squash)));
}

void AArenaPlayerPawn::UpdateBlink()
{
	const bool bBlinkOff = Health->IsInvulnerable() &&
		FMath::Fmod(GetWorld()->GetTimeSeconds(), BlinkPeriod) < BlinkPeriod * 0.5f;
	Body->SetVisibility(!bBlinkOff);
}

void AArenaPlayerPawn::Die()
{
	Body->SetVisibility(false, true);

	if (AArenaGameMode* GameMode = GetWorld()->GetAuthGameMode<AArenaGameMode>())
	{
		GameMode->OnPlayerDied();
	}
}
