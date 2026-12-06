#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "WLPipeline.generated.h"

// Helpers for the Python scripts in Scripts/ (headless asset pipeline)
UCLASS()
class UWLPipeline : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Waits until all asynchronous builds (Nanite meshes, textures, shaders) are done. Call before
	// quitting the editor, otherwise the data is missing and the game rebuilds it at startup (it has hung there before).
	UFUNCTION(BlueprintCallable, Category = "Wattlands")
	static void FinishAllCompilation();
};
