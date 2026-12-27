#pragma once

#include "CoreMinimal.h"

// 10.5 Seasons: autumn leaves tint foliage and ground, winter lays snow down into the valley.
// Mode as in the menu: 0 automatic (per world), 1 summer, 2 autumn, 3 winter.
// ponytail: trees and rocks hang off the glTF material (M_Gltf) and stay green; recolor only
// once the winter shots with green trees no longer hold up.
namespace WLSeason
{
	inline constexpr int32 NumModes = 4;

	// Mode name in German (translated via WLSettings::T)
	const TCHAR* Name(int32 Mode);

	// The effective mode: -wlseason= from the command line, otherwise the profile value;
	// -wlcycle= overrides both (WLDevCycle.h)
	int32 EffectiveMode(int32 ProfileMode);

	// Autumn leaves 0..1 per mode and map, snow 0..1 per mode
	float Leaf(int32 Mode, const FString& Map);
	float Snow(int32 Mode);
	// 118.1: the Ice world lies under snow in every season of the menu; 119.1: none in the rainforest nor on the Coast
	float Snow(int32 Mode, const FString& Map);

	// Writes both values to MPC_Season; call once per frame after WLWeather::Apply.
	// -wlseason= forces a mode (screenshots, check run).
	void Apply(UWorld* World, int32 Mode, const FString& Map);
}
