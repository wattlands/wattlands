#include "WLPipeline.h"
#include "AssetCompilingManager.h"

void UWLPipeline::FinishAllCompilation()
{
	FAssetCompilingManager::Get().FinishAllCompilation();
}
