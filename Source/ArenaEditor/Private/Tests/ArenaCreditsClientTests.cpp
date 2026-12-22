// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "CommonActionWidget.h"
#include "CommonInputSubsystem.h"
#include "Components/DynamicEntryBoxBase.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Input/Events.h"
#include "Input/HittestGrid.h"
#include "InputCoreTypes.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Layout/WidgetPath.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "PrimaryGameLayout.h"
#include "Rendering/DrawElements.h"
#include "Types/PaintArgs.h"
#include "UI/ArenaCreditsWidget.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaStartupWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Widgets/SVirtualWindow.h"

namespace ArenaCreditsClientTests
{
	class FVisitCredits : public IAutomationLatentCommand
	{
	public:
		explicit FVisitCredits(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test->AddError(FString::Printf(TEXT("Credits timed out at visit %d, step %d"), Visit, Step));
				return Finish();
			}

			UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			ULocalPlayer* Player = World ? World->GetFirstLocalPlayerFromController() : nullptr;
			UPrimaryGameLayout* Layout = UPrimaryGameLayout::GetPrimaryGameLayout(Player);
			UCommonUIActionRouterBase* Router = ULocalPlayer::GetSubsystem<UCommonUIActionRouterBase>(Player);
			UCommonActivatableWidgetContainerBase* Stack = Layout ? Layout->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu"))) : nullptr;
			if (!Stack || !Router || !Stack->GetActiveWidget() || Stack->GetActiveWidget() != Router->GetLeafmostActivatableWidget())
			{
				return false;
			}

			if (Step == 0)
			{
				if (!Cast<UArenaStartupWidget>(Stack->GetActiveWidget()))
				{
					return false;
				}

				Input = UCommonInputSubsystem::Get(Player);
				OriginalInput = Input->GetCurrentInputType();
				UClass* Class = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C"));
				Menu = Layout->PushWidgetToLayerStack<UArenaMainMenuWidget>(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu")), Class);
				++Step;
				return false;
			}

			if (Step == 1)
			{
				if (!Menu.IsValid() || Stack->GetActiveWidget() != Menu.Get())
				{
					return false;
				}
				UArenaMenuNavButton* Button = Cast<UArenaMenuNavButton>(Menu->GetWidgetFromName(TEXT("CreditsButton")));
				if (!Test->TestNotNull(TEXT("Credits navigation blade"), Button))
				{
					return Finish();
				}
				if (Visit > 0)
				{
					Test->TestTrue(TEXT("Slate focus returns to Credits"), Button->HasAnyUserFocus() || Button->HasFocusedDescendants());
					Test->TestTrue(TEXT("Focus target restored to Credits"), Menu->GetDesiredFocusTarget() == Button);
					Test->TestEqual(TEXT("Only the Credits layer was popped"), Stack->GetNumWidgets(), InitialDepth);
					if (Visit == 4)
					{
						return Finish();
					}
				}
				InitialDepth = Stack->GetNumWidgets();
				Input->SetCurrentInputType(Visit == 1 ? ECommonInputType::Gamepad : ECommonInputType::MouseAndKeyboard);
				Button->ProcessEvent(Button->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
				++Step;
				return false;
			}

			UArenaCreditsWidget* Page = Cast<UArenaCreditsWidget>(Stack->GetActiveWidget());
			if (!Page)
			{
				return false;
			}
			ActivePage = Page;
			UScrollBox* Scroll = CastChecked<UScrollBox>(Page->GetWidgetFromName(TEXT("CreditsScroll")));
			TSharedRef<SWidget> Slate = Page->TakeWidget();
			FWidgetPath MousePath;
			const FGeometry Geometry = ArrangePage(Slate, MousePath);
			if (Scroll->GetCachedGeometry().GetLocalSize().Y <= 0.0f)
			{
				return false;
			}
			auto* Bar = CastChecked<UUserWidget>(Page->GetWidgetFromName(TEXT("BottomActionBar")));
			auto* Actions = CastChecked<UDynamicEntryBoxBase>(Bar->GetWidgetFromName(TEXT("ActionBar")));
			if (Actions->GetAllEntries().IsEmpty())
			{
				return false;
			}
			Test->TestTrue(TEXT("Slate schedules native playback ticks"), Slate->GetCanTick());
			CheckLayout(Page, Scroll, Geometry, Bar, MousePath);
			Test->TestTrue(TEXT("Slate focus enters Credits"), Page->HasAnyUserFocus() || Page->HasFocusedDescendants());
			Test->TestTrue(TEXT("Page requests focus"), Page->GetDesiredFocusTarget() == Page);
			Test->TestEqual(TEXT("One Credits page on stack"), Stack->GetNumWidgets(), InitialDepth + 1);
			Test->TestEqual(TEXT("Each visit starts at zero"), Scroll->GetScrollOffset(), 0.0f);
			Test->TestTrue(TEXT("Roster can scroll"), Scroll->GetScrollOffsetOfEnd() > 0.0f);
			UUserWidget* Pause = nullptr;
			UUserWidget* Back = nullptr;
			CheckPrompts(Page, Actions, Pause, Back);
			if (Visit == 3)
			{
				if (!FApp::CanEverRender())
				{
					// Exercise the whole roll even when the editable roster grows.
					const float DeltaSeconds = FMath::Max(0.1f, Scroll->GetScrollOffsetOfEnd() / 1000.0f);
					for (int32 Frame = 0; Page->IsActivated() && Frame < 1200; ++Frame)
					{
						Slate->Tick(Geometry, FApp::GetCurrentTime(), DeltaSeconds);
					}
					Test->TestFalse(TEXT("Automatic return"), Page->IsActivated());
				}
			}
			else
			{
				CheckControls(Router, Scroll, Slate, Geometry, MousePath, Pause, Back);
			}
			++Visit;
			Step = 1;
			return false;
		}

	private:
		void CheckLayout(const UArenaCreditsWidget* Page, const UScrollBox* Scroll, const FGeometry& Geometry,
			const UUserWidget* Bar, const FWidgetPath& MousePath) const
		{
			const FSlateRect Body = Scroll->GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect Header = Page->GetWidgetFromName(TEXT("PageTitle"))->GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect Footer = Bar->GetCachedGeometry().GetLayoutBoundingRect();
			Test->TestTrue(TEXT("Scroll viewport stays between fixed header and footer"),
				Header.Bottom <= Body.Top && Body.Bottom <= Footer.Top);
			const FSlateRect Screen = Geometry.GetLayoutBoundingRect();
			auto CheckCenter = [this, Screen](const TCHAR* Label, const FSlateRect& Bounds)
			{
				Test->TestTrue(FString::Printf(TEXT("%s centered at %.0f wide"), Label, Screen.GetSize().X),
					FMath::Abs(Bounds.GetCenter().X - Screen.GetCenter().X) <= 1.0f);
			};
			CheckCenter(TEXT("Title"), Header);
			CheckCenter(TEXT("Scroll viewport"), Body);
			CheckCenter(TEXT("Action bar"), Footer);
			for (const TCHAR* Layer : {TEXT("ArenaBackdrop"), TEXT("BackdropBlur"), TEXT("Backdrop"), TEXT("CenterLight")})
			{
				const FSlateRect Bounds = Page->GetWidgetFromName(Layer)->GetCachedGeometry().GetLayoutBoundingRect();
				Test->TestTrue(FString::Printf(TEXT("%s fills the screen"), Layer),
					Bounds.GetSize().Equals(Screen.GetSize(), 1.0f) && Bounds.GetCenter().Equals(Screen.GetCenter(), 1.0f));
			}
			const auto* Entries = CastChecked<UDynamicEntryBoxBase>(Page->GetWidgetFromName(TEXT("Entries")));
			int32 VisibleFields = 0;
			for (const UUserWidget* Entry : Entries->GetAllEntries())
			{
				for (const TCHAR* Field : {TEXT("SectionText"), TEXT("RoleText"), TEXT("AttributionText"), TEXT("DetailsText")})
				{
					const UWidget* Text = Entry->GetWidgetFromName(Field);
					const FSlateRect Bounds = Text->GetCachedGeometry().GetLayoutBoundingRect();
					if (Text->IsVisible() && Bounds.GetSize().X > 0.0f && Bounds.Bottom > Body.Top && Bounds.Top < Body.Bottom)
					{
						CheckCenter(Field, Bounds);
						++VisibleFields;
					}
				}
			}
			Test->TestTrue(TEXT("Roster text is visible"), VisibleFields > 0);
			Test->TestTrue(TEXT("Pointer over the roster hits the scroll viewport"),
				MousePath.ContainsWidget(Scroll->GetCachedWidget().Get()));
		}

		FGeometry ArrangePage(const TSharedRef<SWidget>& Slate, FWidgetPath& OutMousePath) const
		{
			if (FApp::CanEverRender())
			{
				const FGeometry Geometry = Slate->GetCachedGeometry();
				FSlateApplication& App = FSlateApplication::Get();
				OutMousePath = App.LocateWindowUnderMouse(Geometry.GetLayoutBoundingRect().GetCenter(), App.GetInteractiveTopLevelWindows());
				return Geometry;
			}

			// NullRHI skips the viewport's Slate pass. Arrange this page without a render target.
			const FVector2D Sizes[] = {FVector2D(1920, 1080), FVector2D(1280, 720), FVector2D(2520, 1080), FVector2D(1920, 1080)};
			const FVector2D Size = Sizes[Visit];
			const FGeometry Geometry = FGeometry::MakeRoot(Size, FSlateLayoutTransform());
			TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow).Size(Size);
			FHittestGrid Grid;
			Grid.SetHittestArea(FVector2D::ZeroVector, Size);
			for (int32 Pass = 0; Pass < 3; ++Pass)
			{
				Slate->SlatePrepass(1.0f);
				FPaintArgs Args(&Window.Get(), Grid, FVector2D::ZeroVector, FApp::GetCurrentTime(), 0.0f);
				FSlateWindowElementList Elements(Window);
				Slate->Paint(Args, Geometry, Geometry.GetLayoutBoundingRect(), Elements, 0, FWidgetStyle(), true);
			}
			TArray<FWidgetAndPointer> Hits = Grid.GetBubblePath(Size * 0.5, 0.0f, false);
			OutMousePath = FWidgetPath(Hits);
			return Geometry;
		}

		void CheckPrompts(UArenaCreditsWidget* Page, UDynamicEntryBoxBase* Actions, UUserWidget*& OutPause, UUserWidget*& OutBack) const
		{
			const bool bChinese = FInternationalization::Get().GetCurrentLanguage()->GetTwoLetterISOLanguageName() == TEXT("zh");
			auto* Title = CastChecked<UTextBlock>(Page->GetWidgetFromName(TEXT("PageTitle")));
			Test->TestEqual(TEXT("Localized title"), Title->GetText().ToString(), FString(bChinese ? TEXT("制作名单") : TEXT("CREDITS")));
			Test->TestEqual(TEXT("Four action buttons"), Actions->GetAllEntries().Num(), 4);
			for (UUserWidget* Action : Actions->GetAllEntries())
			{
				auto* Icon = Cast<UCommonActionWidget>(Action->GetWidgetFromName(TEXT("InputActionWidget")));
				auto* Label = CastChecked<UTextBlock>(Action->GetWidgetFromName(TEXT("Text_ActionName")));
				const FString Text = Label->GetText().ToString();
				Test->TestTrue(FString::Printf(TEXT("Key glyph %s visit %d"), *Text, Visit), Icon && Icon->GetIcon().DrawAs != ESlateBrushDrawType::NoDrawType);
				if (Text == (bChinese ? TEXT("暂停") : TEXT("PAUSE")))
				{
					OutPause = Action;
				}
				if (Text == TEXT("返回") || Text.Equals(TEXT("Back"), ESearchCase::IgnoreCase))
				{
					OutBack = Action;
				}
			}
			Test->TestNotNull(TEXT("Localized playback button"), OutPause);
			Test->TestNotNull(TEXT("Back button"), OutBack);
			if (Visit == 0)
			{
				FInternationalization& Internationalization = FInternationalization::Get();
				const FString OriginalLanguage = Internationalization.GetCurrentLanguage()->GetName();
				Internationalization.SetCurrentLanguage(bChinese ? TEXT("en") : TEXT("zh-Hans"));
				Test->TestEqual(TEXT("Open page refreshes language"), Title->GetText().ToString(), FString(bChinese ? TEXT("CREDITS") : TEXT("制作名单")));
				Internationalization.SetCurrentLanguage(OriginalLanguage);
			}
		}

		void CheckControls(UCommonUIActionRouterBase* Router, UScrollBox* Scroll, const TSharedRef<SWidget>& Slate,
			const FGeometry& Geometry, FWidgetPath& MousePath, UUserWidget* Pause, UUserWidget* Back) const
		{
			auto Press = [this, Router](FKey Key)
			{
				Test->TestTrue(Key.ToString(), Router->ProcessInput(Key, IE_Pressed) == ERouteUIInputResult::Handled);
				Router->ProcessInput(Key, IE_Released);
			};

			if (Visit == 2 && Pause)
			{
				Pause->ProcessEvent(Pause->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
			}
			else
			{
				Press(Visit == 1 ? EKeys::Gamepad_FaceButton_Left : EKeys::SpaceBar);
			}
			Slate->Tick(Geometry, FApp::GetCurrentTime(), 4.0f);
			Test->TestEqual(TEXT("Paused before manual input"), Scroll->GetScrollOffset(), 0.0f);
			Press(Visit == 1 ? EKeys::Gamepad_DPad_Down : EKeys::Down);
			const float Forward = Scroll->GetScrollOffset();
			Test->TestTrue(TEXT("Scroll forward"), Forward > 0.0f);
			Press(Visit == 1 ? EKeys::Gamepad_DPad_Up : EKeys::Up);
			Test->TestTrue(TEXT("Scroll back"), Scroll->GetScrollOffset() < Forward);
			if (Visit == 0 && MousePath.IsValid() && Forward > 0.0f)
			{
				// Start playing so a wheel event must both move the list and pause playback.
				Press(EKeys::SpaceBar);
				const FVector2D Center = Geometry.GetLayoutBoundingRect().GetCenter();
				auto Roll = [&](float Delta)
				{
					FSlateApplication& App = FSlateApplication::Get();
					const TSet<FKey> Buttons;
					const FPointerEvent Wheel(App.GetUserIndexForMouse(), FSlateApplication::CursorPointerIndex,
						Center, Center, Buttons, EKeys::Invalid, Delta, FModifierKeysState());
					Test->TestTrue(TEXT("Slate routes wheel to Credits"), App.RouteMouseWheelOrGestureEvent(MousePath, Wheel).IsEventHandled());
					if (!FApp::CanEverRender())
					{
						ArrangePage(Slate, MousePath);
					}
				};
				const UWidget* List = Scroll->GetChildAt(0);
				const float OriginalTop = List->GetCachedGeometry().GetLayoutBoundingRect().Top;
				Roll(-1.0f);
				Test->TestEqual(TEXT("Wheel down advances one browse step"), Scroll->GetScrollOffset(), Forward);
				if (!FApp::CanEverRender())
				{
					Test->TestTrue(TEXT("Wheel moves the visible list up"), List->GetCachedGeometry().GetLayoutBoundingRect().Top < OriginalTop);
				}
				Roll(1.0f);
				Test->TestEqual(TEXT("Wheel up returns to the top"), Scroll->GetScrollOffset(), 0.0f);
				if (!FApp::CanEverRender())
				{
					Test->TestEqual(TEXT("List moves back into place"), List->GetCachedGeometry().GetLayoutBoundingRect().Top, OriginalTop);
					const float End = Scroll->GetScrollOffsetOfEnd();
					Roll(-FMath::CeilToFloat(End / Forward));
					Test->TestEqual(TEXT("Wheel clamps at the last group"), Scroll->GetScrollOffset(), End);
					const auto* Bar = CastChecked<UUserWidget>(ActivePage->GetWidgetFromName(TEXT("BottomActionBar")));
					CheckLayout(ActivePage.Get(), Scroll, Geometry, Bar, MousePath);
					Slate->Tick(Geometry, FApp::GetCurrentTime(), 5.0f);
					Test->TestTrue(TEXT("Wheel pauses automatic return"), ActivePage->IsActivated());
					Roll(1.0f);
					Test->TestTrue(TEXT("Wheel reverses away from the end"), Scroll->GetScrollOffset() < End);
				}
			}
			const float PausedAt = Scroll->GetScrollOffset();
			Slate->Tick(Geometry, FApp::GetCurrentTime(), 5.0f);
			Test->TestEqual(TEXT("Manual input pauses movement"), Scroll->GetScrollOffset(), PausedAt);
			Press(Visit == 1 ? EKeys::Gamepad_FaceButton_Left : EKeys::SpaceBar);
			Slate->Tick(Geometry, FApp::GetCurrentTime(), 0.1f);
			Test->TestTrue(TEXT("Movement resumes"), Scroll->GetScrollOffset() > PausedAt);
			if (Visit < 2)
			{
				Press(Visit == 1 ? EKeys::Gamepad_FaceButton_Right : EKeys::Escape);
			}
			else if (Back)
			{
				Back->ProcessEvent(Back->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
			}
		}

		bool Finish()
		{
			if (ActivePage.IsValid() && ActivePage->IsActivated())
			{
				ActivePage->DeactivateWidget();
			}
			if (Input.IsValid())
			{
				Input->SetCurrentInputType(OriginalInput);
			}
			if (Menu.IsValid())
			{
				Menu->DeactivateWidget();
			}
			return true;
		}

		FAutomationTestBase* Test;
		TWeakObjectPtr<UArenaMainMenuWidget> Menu;
		TWeakObjectPtr<UArenaCreditsWidget> ActivePage;
		TWeakObjectPtr<UCommonInputSubsystem> Input;
		ECommonInputType OriginalInput = ECommonInputType::MouseAndKeyboard;
		double Deadline = FPlatformTime::Seconds() + 45.0;
		int32 InitialDepth = 0;
		int32 Visit = 0;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCreditsNavigationTest, "Arena.UI.FrontEnd.Credits.Navigation",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FArenaCreditsNavigationTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(ArenaCreditsClientTests::FVisitCredits(this));
	return true;
}

#endif
