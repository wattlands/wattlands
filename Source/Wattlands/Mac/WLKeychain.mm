#include "WLKeychain.h"
#include "Mac/MacSystemIncludes.h" // Carbon also has an FVector; the macro works around the conflict
#include "Apple/PreAppleSystemHeaders.h"
#import <Foundation/Foundation.h>
#import <Security/Security.h>
#include "Apple/PostAppleSystemHeaders.h"

// No ARC (like WLBleMac.mm): release CFResult by hand, texts with release

namespace
{
	NSMutableDictionary* Query(NSString* Service, NSString* Account)
	{
		return [@{
			(__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
			(__bridge id)kSecAttrService: Service,
			(__bridge id)kSecAttrAccount: Account,
		} mutableCopy];
	}
}

bool WLKeychain::Save(const TCHAR* Service, const FString& Account, const FString& Value)
{
	NSString* S = FString(Service).GetNSString();
	NSString* A = Account.GetNSString();
	NSData* Data = [Value.GetNSString() dataUsingEncoding:NSUTF8StringEncoding];
	Delete(Service, Account); // SecItemAdd does not create a second entry
	NSMutableDictionary* Item = Query(S, A);
	Item[(__bridge id)kSecValueData] = Data;
	const OSStatus Status = SecItemAdd((__bridge CFDictionaryRef)Item, nullptr);
	[Item release];
	if (Status != errSecSuccess)
	{
		// -25299 duplicate (entry not deletable or added in between), -25308 no user interaction allowed
		UE_LOG(LogTemp, Warning, TEXT("WL keychain: saving %s/%s failed, OSStatus %d"), Service, *Account, int32(Status));
	}
	return Status == errSecSuccess;
}

bool WLKeychain::Load(const TCHAR* Service, const FString& Account, FString& OutValue)
{
	NSString* S = FString(Service).GetNSString();
	NSMutableDictionary* Item = Query(S, Account.GetNSString());
	Item[(__bridge id)kSecReturnData] = @YES;
	Item[(__bridge id)kSecMatchLimit] = (__bridge id)kSecMatchLimitOne;
	CFTypeRef Result = nullptr;
	const OSStatus Status = SecItemCopyMatching((__bridge CFDictionaryRef)Item, &Result);
	[Item release];
	if (Status != errSecSuccess || !Result)
	{
		return false;
	}
	NSData* Data = (NSData*)Result;
	NSString* Text = [[NSString alloc] initWithData:Data encoding:NSUTF8StringEncoding];
	CFRelease(Result);
	if (!Text)
	{
		return false;
	}
	OutValue = FString(Text);
	[Text release];
	return true;
}

void WLKeychain::Delete(const TCHAR* Service, const FString& Account)
{
	NSString* S = FString(Service).GetNSString();
	NSMutableDictionary* Item = Query(S, Account.GetNSString());
	SecItemDelete((__bridge CFDictionaryRef)Item);
	[Item release];
}
