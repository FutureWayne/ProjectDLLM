// Copyright Ludens Studio. All Rights Reserved.

#include "Messages/ArenaRoomChat.h"

#include "Internationalization/BreakIterator.h"
#include "Internationalization/IBreakIterator.h"

EArenaRoomChatResult FArenaRoomChatRules::Validate(FString& InOutBody)
{
	// Bound pathological combining sequences before invoking the Unicode break iterator.
	if (InOutBody.Len() > MaxCharacters * 16)
	{
		return EArenaRoomChatResult::TooLong;
	}

	InOutBody.TrimStartAndEndInline();
	bool bHasText = false;
	for (int32 Index = 0; Index < InOutBody.Len(); ++Index)
	{
		const TCHAR Char = InOutBody[Index];
		if (Char < 0x20 || (Char >= 0x7f && Char <= 0x9f)
			|| (Char >= 0x2028 && Char <= 0x202e) || (Char >= 0x2066 && Char <= 0x2069))
		{
			return EArenaRoomChatResult::InvalidText;
		}

		if (Char >= 0xd800 && Char <= 0xdfff)
		{
			if (Char > 0xdbff || ++Index >= InOutBody.Len() || InOutBody[Index] < 0xdc00 || InOutBody[Index] > 0xdfff)
			{
				return EArenaRoomChatResult::InvalidText;
			}
		}
		bHasText |= !FChar::IsWhitespace(Char) && (Char < 0x200b || Char > 0x200f) && Char != 0xfeff && Char != 0x2060;
	}
	if (!bHasText)
	{
		return EArenaRoomChatResult::Empty;
	}

	if (InOutBody.Len() > MaxCharacters)
	{
		const TSharedRef<IBreakIterator> Boundaries = FBreakIterator::CreateCharacterBoundaryIterator();
		Boundaries->SetStringRef(InOutBody);
		Boundaries->ResetToBeginning();
		int32 Count = 0;
		while (Boundaries->MoveToNext() != INDEX_NONE)
		{
			if (++Count > MaxCharacters)
			{
				return EArenaRoomChatResult::TooLong;
			}
		}
	}
	return EArenaRoomChatResult::Accepted;
}

EArenaRoomChatResult FArenaRoomChatRules::Accept(FString& InOutBody, double NowSeconds)
{
	SentAt.RemoveAll([NowSeconds](double Time)
	{
		return NowSeconds - Time >= WindowSeconds;
	});
	if (SentAt.Num() >= MaxMessages)
	{
		return EArenaRoomChatResult::RateLimited;
	}

	const EArenaRoomChatResult Result = Validate(InOutBody);
	if (Result == EArenaRoomChatResult::Accepted)
	{
		SentAt.Add(NowSeconds);
	}
	return Result;
}
