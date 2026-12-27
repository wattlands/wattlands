#include "WLCrowdAnim.h"
#include "Animation/AnimInstanceProxy.h"
#include "Animation/AnimNodeBase.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimationPoseData.h"
#include "AnimationRuntime.h"

// The worker thread only sees this copy: AWLRoad::Tick may write the instance while the figure evaluates
struct FWLCrowdAnimProxy : public FAnimInstanceProxy
{
	explicit FWLCrowdAnimProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}

	virtual void PreUpdate(UAnimInstance* Instance, float DeltaSeconds) override // game thread
	{
		FAnimInstanceProxy::PreUpdate(Instance, DeltaSeconds);
		UWLCrowdAnim* Crowd = CastChecked<UWLCrowdAnim>(Instance);
		Crowd->Advance(DeltaSeconds);
		Loop = Crowd->Loop;
		OldLoop = Crowd->OldLoop;
		LoopT = Crowd->LoopT;
		OldT = Crowd->OldT;
		Fade = Crowd->Fade;
		LookYaw = Crowd->LookYaw;
	}

	virtual bool Evaluate(FPoseContext& Output) override
	{
		if (!Loop)
		{
			Output.ResetToRefPose();
			return true;
		}
		Sample(*Loop, LoopT, Output);
		if (OldLoop && Fade < 1.f)
		{
			FPoseContext Old(Output);
			Sample(*OldLoop, OldT, Old);
			FAnimationPoseData Now(Output);
			const FAnimationPoseData Was(Old);
			FAnimationRuntime::BlendTwoPosesTogetherInPlace(Now, Was, FMath::SmoothStep(0.f, 1.f, Fade));
		}
		if (FMath::Abs(LookYaw) > 0.1f)
		{
			Turn(Output.Pose, TEXT("neck_01"), LookYaw * 0.4f);
			Turn(Output.Pose, TEXT("head"), LookYaw * 0.6f);
		}
		return true;
	}

private:
	static void Sample(const UAnimSequence& Sequence, float AtS, FPoseContext& Out)
	{
		FAnimationPoseData Data(Out);
		Sequence.GetAnimationPose(Data, FAnimExtractContext(static_cast<double>(AtS), false, {}, true));
	}

	// Turns a bone about the figure's vertical: the turn in component space, brought into the parent's frame
	static void Turn(FCompactPose& Pose, FName Name, float Deg)
	{
		const FBoneContainer& Bones = Pose.GetBoneContainer();
		const int32 MeshBone = Bones.GetPoseBoneIndexForBoneName(Name);
		const FCompactPoseBoneIndex Bone = MeshBone == INDEX_NONE ? FCompactPoseBoneIndex(INDEX_NONE)
			: Bones.MakeCompactPoseIndex(FMeshPoseBoneIndex(MeshBone));
		if (!Bone.IsValid())
		{
			return;
		}
		FQuat Parent = FQuat::Identity;
		for (FCompactPoseBoneIndex P = Pose.GetParentBoneIndex(Bone); P.IsValid(); P = Pose.GetParentBoneIndex(P))
		{
			Parent = Pose[P].GetRotation() * Parent;
		}
		const FQuat Yaw(FVector::UpVector, FMath::DegreesToRadians(Deg));
		Pose[Bone].SetRotation((Parent.Inverse() * Yaw * Parent * Pose[Bone].GetRotation()).GetNormalized());
	}

	const UAnimSequence* Loop = nullptr;
	const UAnimSequence* OldLoop = nullptr;
	float LoopT = 0.f, OldT = 0.f, Fade = 1.f, LookYaw = 0.f;
};

FAnimInstanceProxy* UWLCrowdAnim::CreateAnimInstanceProxy()
{
	return new FWLCrowdAnimProxy(this);
}

void UWLCrowdAnim::StartLoop(UAnimSequence* NewLoop, float AtS, float NewRate)
{
	Loop = NewLoop;
	OldLoop = nullptr;
	LoopT = AtS;
	Rate = NewRate;
	Fade = 1.f;
	LookYaw = 0.f;
}

bool UWLCrowdAnim::FadeTo(UAnimSequence* NewLoop, float AtS)
{
	if (Fade < 1.f || !NewLoop)
	{
		return false;
	}
	OldLoop = Loop;
	OldT = LoopT;
	Loop = NewLoop;
	LoopT = AtS;
	Fade = 0.f;
	return true;
}

float UWLCrowdAnim::Phase() const
{
	const float Length = Loop ? Loop->GetPlayLength() : 0.f;
	return Length > 0.f ? LoopT / Length : 0.f;
}

void UWLCrowdAnim::Advance(float DeltaSeconds)
{
	const auto Step = [&](const UAnimSequence* Sequence, float& T)
	{
		const float Length = Sequence ? Sequence->GetPlayLength() : 0.f;
		T = Length > 0.f ? FMath::Fmod(T + DeltaSeconds * Rate, Length) : 0.f;
	};
	Step(Loop, LoopT);
	Step(OldLoop, OldT);
	Fade = FMath::Min(1.f, Fade + DeltaSeconds / FadeS);
}
