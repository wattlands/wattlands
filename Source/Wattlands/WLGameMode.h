#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "WLGameMode.generated.h"

class AWLBike;

UCLASS()
class AWLGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AWLGameMode();
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// Race (8.4, 22.1): one lap against the configured field; the pacer groups leave the world for it
	void StartRace();
	// Group ride (8.5): leader with three followers at the start line, the leader waits for the player
	void StartGroupRide();

private:
	void ClearBots();
	// spawn deferred: otherwise the bike takes over the player controller on spawn (AutoPossessPlayer)
	AWLBike* SpawnBot();
	// 11.2: own state up, riders in sight spawned and updated, riders gone destroyed
	void SyncNet();
	TMap<uint16, TWeakObjectPtr<AWLBike>> RemoteBikes;
	bool bRouteMapsSent = false; // 34.1: the interpolator has the lines of all routes (48.3)
};
