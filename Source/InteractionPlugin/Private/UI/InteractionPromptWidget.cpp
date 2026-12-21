// Copyright Daniel Raquel. All Rights Reserved.

#include "UI/InteractionPromptWidget.h"
#include "Components/InteractableComponent.h"
#include "Components/InteractionComponent.h"
#include "Types/CGFInteractionTypes.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/TextBlock.h"
#include "Components/Spacer.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace InteractionPromptRows
{
	/** One row of the prompt: the key's label, whether the key is held, and the option's text. */
	struct FRow
	{
		FText Key;
		bool bHold = false;
		FText Action;

		/** What the row says after its key: "hold  Pour" for a hold, "Open" for an option that runs at once. */
		FText ActionText() const
		{
			return bHold ? FText::Format(NSLOCTEXT("InteractionPrompt", "HoldAction", "hold  {0}"), Action) : Action;
		}
	};

	/**
	 * What the prompt says for a point: its status line, and a row for each interact key it offers Interactor an option
	 * on, the first key's first. BuildLines turns the rows into text; the widget draws them.
	 */
	void Build(const UInteractableComponent* Point, AActor* Interactor, const FText& KeyText, const FText& AlternateKeyText,
		FText& OutStatus, TArray<FRow>& OutRows)
	{
		OutStatus = FText::GetEmpty();
		OutRows.Reset();
		if (!Point)
		{
			return;
		}
		OutStatus = Point->GetStatusTextFor(Interactor);
		for (const bool bAlternate : { false, true })
		{
			FInteractionOption Option;
			if (!Point->GetOptionForKey(Interactor, bAlternate, Option))
			{
				continue;
			}
			FRow& Row = OutRows.AddDefaulted_GetRef();
			Row.Key = bAlternate ? AlternateKeyText : KeyText;
			Row.bHold = Option.bRequiresHold && Option.HoldDuration > 0.0f;
			Row.Action = Option.DisplayText.IsEmpty() ? NSLOCTEXT("InteractionPrompt", "DefaultAction", "Interact") : Option.DisplayText;
		}
	}
}

void UInteractionPromptWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	BuildWidgetTree();
}

void UInteractionPromptWidget::NativeConstruct()
{
	Super::NativeConstruct();

	// Start collapsed
	SetVisibility(ESlateVisibility::Collapsed);
}

void UInteractionPromptWidget::BuildWidgetTree()
{
	if (!WidgetTree)
	{
		return;
	}

	// Root: UBorder
	RootBorder = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("PromptBorder"));
	RootBorder->SetBrush(PromptBackgroundBrush);
	RootBorder->SetBrushColor(PromptBackgroundTint);
	RootBorder->SetPadding(FMargin(12.f, 6.f));
	WidgetTree->RootWidget = RootBorder;

	// Top to bottom: [status line] [first row] [second row] [hold bar]
	UVerticalBox* VBox = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("PromptVBox"));
	RootBorder->AddChild(VBox);

	StatusLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
	StatusLabel->SetColorAndOpacity(FSlateColor(StatusTextColor));
	if (ActionTextFont.HasValidFont())
	{
		StatusLabel->SetFont(ActionTextFont);
	}
	StatusLabel->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* StatusSlot = VBox->AddChildToVerticalBox(StatusLabel))
	{
		StatusSlot->SetPadding(FMargin(0.f, 0.f, 0.f, 4.f));
	}

	// A row: [key icon area] [spacer] [action text]
	auto BuildRow = [this, VBox](const TCHAR* Name, const FText& KeyText, TObjectPtr<UTextBlock>& OutKeyLabel, TObjectPtr<UTextBlock>& OutActionLabel)
	{
		const FString Prefix(Name);
		UHorizontalBox* HBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), *(Prefix + TEXT("HBox")));
		VBox->AddChildToVerticalBox(HBox);

		// Key icon area: Overlay with icon brush + key text
		UOverlay* KeyOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), *(Prefix + TEXT("KeyOverlay")));

		UImage* KeyBg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), *(Prefix + TEXT("KeyBgImage")));
		// An unset brush draws a WHITE box, which hid the white key letter. Without an authored frame, draw a dark one.
		FSlateBrush KeyFrame = KeyIconBrush;
		if (!KeyFrame.GetResourceObject())
		{
			KeyFrame.TintColor = FSlateColor(FLinearColor(0.16f, 0.16f, 0.2f, 1.0f));
			KeyFrame.ImageSize = FVector2D(28.0f, 28.0f);
		}
		KeyBg->SetBrush(KeyFrame);
		if (UOverlaySlot* KeyBgSlot = KeyOverlay->AddChildToOverlay(KeyBg))
		{
			KeyBgSlot->SetHorizontalAlignment(HAlign_Center);
			KeyBgSlot->SetVerticalAlignment(VAlign_Center);
		}

		OutKeyLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *(Prefix + TEXT("KeyText")));
		OutKeyLabel->SetText(KeyText);
		OutKeyLabel->SetColorAndOpacity(FSlateColor(KeyTextColor));
		if (KeyTextFont.HasValidFont())
		{
			OutKeyLabel->SetFont(KeyTextFont);
		}
		if (UOverlaySlot* KeyTextSlot = KeyOverlay->AddChildToOverlay(OutKeyLabel))
		{
			KeyTextSlot->SetHorizontalAlignment(HAlign_Center);
			KeyTextSlot->SetVerticalAlignment(VAlign_Center);
		}

		if (UHorizontalBoxSlot* KeyHBSlot = HBox->AddChildToHorizontalBox(KeyOverlay))
		{
			KeyHBSlot->SetVerticalAlignment(VAlign_Center);
		}

		// Spacer
		USpacer* Spacer = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), *(Prefix + TEXT("Spacer")));
		Spacer->SetSize(FVector2D(8.f, 0.f));
		HBox->AddChildToHorizontalBox(Spacer);

		// Action text
		OutActionLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), *(Prefix + TEXT("ActionText")));
		OutActionLabel->SetText(NSLOCTEXT("InteractionPrompt", "DefaultAction", "Interact"));
		OutActionLabel->SetColorAndOpacity(FSlateColor(ActionTextColor));
		if (ActionTextFont.HasValidFont())
		{
			OutActionLabel->SetFont(ActionTextFont);
		}
		if (UHorizontalBoxSlot* ActionSlot = HBox->AddChildToHorizontalBox(OutActionLabel))
		{
			ActionSlot->SetVerticalAlignment(VAlign_Center);
		}
		return HBox;
	};
	FirstRow = BuildRow(TEXT("Prompt"), DefaultKeyText, KeyLabel, ActionLabel);
	SecondRow = BuildRow(TEXT("PromptSecond"), AlternateKeyText, SecondKeyLabel, SecondActionLabel);
	SecondRow->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* SecondSlot = Cast<UVerticalBoxSlot>(SecondRow->Slot))
	{
		SecondSlot->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
	}

	HoldBar = WidgetTree->ConstructWidget<UProgressBar>(UProgressBar::StaticClass(), TEXT("HoldBar"));
	HoldBar->SetPercent(0.0f);
	HoldBar->SetFillColorAndOpacity(ActionTextColor);
	HoldBar->SetVisibility(ESlateVisibility::Collapsed);
	if (UVerticalBoxSlot* BarSlot = VBox->AddChildToVerticalBox(HoldBar))
	{
		BarSlot->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
		BarSlot->SetHorizontalAlignment(HAlign_Fill);
	}
}

void UInteractionPromptWidget::BuildLines(const UInteractableComponent* Point, AActor* Interactor, FText& OutStatus, TArray<FText>& OutRows)
{
	const UInteractionPromptWidget* Defaults = GetDefault<UInteractionPromptWidget>();
	TArray<InteractionPromptRows::FRow> Rows;
	InteractionPromptRows::Build(Point, Interactor, Defaults->DefaultKeyText, Defaults->AlternateKeyText, OutStatus, Rows);
	OutRows.Reset();
	for (const InteractionPromptRows::FRow& Row : Rows)
	{
		OutRows.Add(Row.bHold
			? FText::Format(NSLOCTEXT("InteractionPrompt", "HoldRowLine", "[{0}] {1}"), Row.Key, Row.ActionText())
			: FText::Format(NSLOCTEXT("InteractionPrompt", "PressRowLine", "[{0}]  {1}"), Row.Key, Row.ActionText()));
	}
}

void UInteractionPromptWidget::ShowPromptForPoint(UInteractableComponent* Point)
{
	if (!Point)
	{
		HidePrompt();
		return;
	}

	// Options for THIS player (the interactable may tailor them, e.g. a torch needs a flame to light).
	FText Status;
	TArray<InteractionPromptRows::FRow> Rows;
	InteractionPromptRows::Build(Point, GetOwningPlayerPawn(), DefaultKeyText, AlternateKeyText, Status, Rows);
	if (Rows.Num() == 0 && Status.IsEmpty())
	{
		HidePrompt();
		return;
	}
	ShownPoint = Point;
	bShowsOwnText = false;

	if (StatusLabel)
	{
		StatusLabel->SetText(Status);
		StatusLabel->SetVisibility(Status.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
	auto ShowRow = [&Rows](int32 Index, UWidget* Row, UTextBlock* Key, UTextBlock* Action)
	{
		if (!Row || !Key || !Action)
		{
			return;
		}
		Row->SetVisibility(Rows.IsValidIndex(Index) ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		if (Rows.IsValidIndex(Index))
		{
			Key->SetText(Rows[Index].Key);
			Action->SetText(Rows[Index].ActionText());
		}
	};
	ShowRow(0, FirstRow, KeyLabel, ActionLabel);
	ShowRow(1, SecondRow, SecondKeyLabel, SecondActionLabel);

	// Placed before it shows, so its first frame is at the point.
	UpdatePlacement();
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UInteractionPromptWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!IsPromptVisible())
	{
		return;
	}
	if (!bShowsOwnText && !ShownPoint.IsValid())
	{
		// The point died while it was shown (an item another player picked up).
		HidePrompt();
		return;
	}

	// The hold bar follows the owning pawn's hold. Read here and not from the component's progress event: the widget
	// ticks while it shows, and an event would have to be bound again for every pawn the player comes to own.
	if (HoldBar)
	{
		const APawn* Pawn = GetOwningPlayerPawn();
		const UInteractionComponent* Interaction = Pawn ? Pawn->FindComponentByClass<UInteractionComponent>() : nullptr;
		const bool bHolding = Interaction && Interaction->ChanneledState == EChanneledState::Channeling;
		HoldBar->SetVisibility(bHolding ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
		HoldBar->SetPercent(bHolding ? Interaction->ChanneledProgress : 0.0f);
	}
	UpdatePlacement();
}

FVector2D UInteractionPromptWidget::ClampToViewport(FVector2D Position, FVector2D ViewportSize, float InsidePadding)
{
	auto ClampAxis = [InsidePadding](double Value, double Size)
	{
		return Size < 2.0 * InsidePadding ? Size * 0.5 : FMath::Clamp(Value, static_cast<double>(InsidePadding), Size - InsidePadding);
	};
	return FVector2D(ClampAxis(Position.X, ViewportSize.X), ClampAxis(Position.Y, ViewportSize.Y));
}

void UInteractionPromptWidget::UpdatePlacement()
{
	// Positions are in the viewport's widget units (pixels over the DPI scale), measured from its top left corner, to
	// the prompt's centre.
	const float Scale = UWidgetLayoutLibrary::GetViewportScale(this);
	const FVector2D ViewportSize = Scale > 0.0f ? UWidgetLayoutLibrary::GetViewportSize(this) / Scale : FVector2D::ZeroVector;
	FVector2D Position = ViewportSize * FallbackAnchor;

	const UInteractableComponent* Point = ShownPoint.Get();
	APlayerController* Player = GetOwningPlayer();
	FVector2D Projected;
	if (bFollowPoint && Point && Player
		&& UWidgetLayoutLibrary::ProjectWorldLocationToWidgetPosition(Player, Point->GetInteractionLocation(), Projected, true))
	{
		Position = ClampToViewport(Projected + ScreenOffset, ViewportSize, EdgePadding);
	}

	SetAnchorsInViewport(FAnchors(0.0f, 0.0f, 0.0f, 0.0f));
	SetAlignmentInViewport(FVector2D(0.5, 0.5));
	SetPositionInViewport(Position, false);
}

void UInteractionPromptWidget::ShowPromptText(const FText& Text)
{
	if (Text.IsEmpty())
	{
		HidePrompt();
		return;
	}
	ShownPoint.Reset();
	bShowsOwnText = true;
	// One row with the first key's label and the text; no status line, no second row.
	if (StatusLabel)
	{
		StatusLabel->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (SecondRow)
	{
		SecondRow->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (FirstRow)
	{
		FirstRow->SetVisibility(ESlateVisibility::HitTestInvisible);
	}
	if (KeyLabel)
	{
		KeyLabel->SetText(DefaultKeyText);
	}
	if (ActionLabel)
	{
		ActionLabel->SetText(Text);
	}
	// With no point, the placement is the fallback place.
	UpdatePlacement();
	SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UInteractionPromptWidget::HidePrompt()
{
	ShownPoint.Reset();
	bShowsOwnText = false;
	if (HoldBar)
	{
		HoldBar->SetVisibility(ESlateVisibility::Collapsed);
	}
	SetVisibility(ESlateVisibility::Collapsed);
}

bool UInteractionPromptWidget::IsPromptVisible() const
{
	return GetVisibility() != ESlateVisibility::Collapsed && GetVisibility() != ESlateVisibility::Hidden;
}
