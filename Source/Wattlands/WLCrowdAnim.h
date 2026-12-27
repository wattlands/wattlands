#pragma once

#include "Animation/AnimInstance.h"
#include "WLCrowdAnim.generated.h"

class UAnimSequence;

// 110.2: plays one loop of a pool figure (AWLRoad::UpdateCrowd), cross-fades to the next one at any moment and turns
// neck and head towards the rider. No anim blueprint: the proxy samples the sequences itself
UCLASS(Transient)
class UWLCrowdAnim : public UAnimInstance
{
	GENERATED_BODY()
public:
	static constexpr float FadeS = 0.4f;
	// Starts at once, for a figure that takes its baked pose's place. AtS: seconds into the loop
	void StartLoop(UAnimSequence* NewLoop, float AtS, float NewRate);
	// Cross-fades to NewLoop from AtS on, at the same rate. False (nothing happens) while the last fade still runs,
	// so a third pose never cuts in
	bool FadeTo(UAnimSequence* NewLoop, float AtS);
	const UAnimSequence* Playing() const { return Loop; }
	// Sequence is in the pose: playing, or still fading out
	bool Shows(const UAnimSequence* Sequence) const { return Sequence && (Loop == Sequence || (Fade < 1.f && OldLoop == Sequence)); }
	// Where Playing() is, a share of its length
	float Phase() const;
	float LookYaw = 0.f; // deg, neck and head against the body, + to the figure's right
protected:
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override;
private:
	friend struct FWLCrowdAnimProxy;
	void Advance(float DeltaSeconds);
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> Loop;
	UPROPERTY(Transient)
	TObjectPtr<UAnimSequence> OldLoop;
	float LoopT = 0.f, OldT = 0.f, Rate = 1.f, Fade = 1.f;
};
