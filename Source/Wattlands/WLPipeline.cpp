#include "WLPipeline.h"
#include "AssetCompilingManager.h"
#include "Engine/Texture.h"
#include "Misc/SecureHash.h"

void UWLPipeline::FinishAllCompilation()
{
	FAssetCompilingManager::Get().FinishAllCompilation();
}

FString UWLPipeline::TextureSourceHash(UTexture* Texture)
{
#if WITH_EDITOR
	TArray64<uint8> Pixels;
	if (Texture && Texture->Source.IsValid() && Texture->Source.GetNumBlocks() == 1 && Texture->Source.GetNumLayers() == 1
		&& Texture->Source.GetMipData(Pixels, 0))
	{
		return FString::Printf(TEXT("%lldx%lld-%d-%s"), int64(Texture->Source.GetSizeX()), int64(Texture->Source.GetSizeY()),
			int32(Texture->Source.GetFormat()), *FMD5::HashBytes(Pixels.GetData(), Pixels.Num()));
	}
#endif
	return FString();
}
