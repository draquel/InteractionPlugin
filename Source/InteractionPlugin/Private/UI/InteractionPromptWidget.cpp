// Copyright Daniel Raquel. All Rights Reserved.

#include "UI/InteractionPromptWidget.h"
#include "Components/InteractableComponent.h"
#include "Types/CGFInteractionTypes.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Spacer.h"
#include "Blueprint/WidgetLayoutLibrary.h"
#include "Blueprint/WidgetTree.h"
#include "GameFramework/PlayerController.h"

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

	// Horizontal layout: [key icon area] [spacer] [action text]
	UHorizontalBox* HBox = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("PromptHBox"));
	RootBorder->AddChild(HBox);

	// Key icon area: Overlay with icon brush + key text
	UOverlay* KeyOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("KeyOverlay"));

	UImage* KeyBg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("KeyBgImage"));
	// An unset brush draws a WHITE box, which hid the white key letter. Without an authored frame, draw a dark one.
	FSlateBrush KeyFrame = KeyIconBrush;
	if (!KeyFrame.GetResourceObject())
	{
		KeyFrame.TintColor = FSlateColor(FLinearColor(0.16f, 0.16f, 0.2f, 1.0f));
		KeyFrame.ImageSize = FVector2D(28.0f, 28.0f);
	}
	KeyBg->SetBrush(KeyFrame);
	UOverlaySlot* KeyBgSlot = KeyOverlay->AddChildToOverlay(KeyBg);
	if (KeyBgSlot)
	{
		KeyBgSlot->SetHorizontalAlignment(HAlign_Center);
		KeyBgSlot->SetVerticalAlignment(VAlign_Center);
	}

	KeyLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("KeyText"));
	KeyLabel->SetText(DefaultKeyText);
	KeyLabel->SetColorAndOpacity(FSlateColor(KeyTextColor));
	if (KeyTextFont.HasValidFont())
	{
		KeyLabel->SetFont(KeyTextFont);
	}
	UOverlaySlot* KeyTextSlot = KeyOverlay->AddChildToOverlay(KeyLabel);
	if (KeyTextSlot)
	{
		KeyTextSlot->SetHorizontalAlignment(HAlign_Center);
		KeyTextSlot->SetVerticalAlignment(VAlign_Center);
	}

	UHorizontalBoxSlot* KeyHBSlot = HBox->AddChildToHorizontalBox(KeyOverlay);
	if (KeyHBSlot)
	{
		KeyHBSlot->SetVerticalAlignment(VAlign_Center);
	}

	// Spacer
	USpacer* Spacer = WidgetTree->ConstructWidget<USpacer>(USpacer::StaticClass(), TEXT("PromptSpacer"));
	Spacer->SetSize(FVector2D(8.f, 0.f));
	HBox->AddChildToHorizontalBox(Spacer);

	// Action text
	ActionLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ActionText"));
	ActionLabel->SetText(NSLOCTEXT("InteractionPrompt", "DefaultAction", "Interact"));
	ActionLabel->SetColorAndOpacity(FSlateColor(ActionTextColor));
	if (ActionTextFont.HasValidFont())
	{
		ActionLabel->SetFont(ActionTextFont);
	}
	UHorizontalBoxSlot* ActionSlot = HBox->AddChildToHorizontalBox(ActionLabel);
	if (ActionSlot)
	{
		ActionSlot->SetVerticalAlignment(VAlign_Center);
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
	const TArray<FInteractionOption> Options = Point->GetInteractionOptions(GetOwningPlayerPawn());
	if (Options.Num() == 0)
	{
		HidePrompt();
		return;
	}
	ShownPoint = Point;
	bShowsOwnText = false;
	if (ActionLabel)
	{
		const FInteractionOption& FirstOption = Options[0];
		if (!FirstOption.DisplayText.IsEmpty())
		{
			ActionLabel->SetText(FirstOption.DisplayText);
		}
		else
		{
			ActionLabel->SetText(NSLOCTEXT("InteractionPrompt", "DefaultAction", "Interact"));
		}
	}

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
	SetVisibility(ESlateVisibility::Collapsed);
}

bool UInteractionPromptWidget::IsPromptVisible() const
{
	return GetVisibility() != ESlateVisibility::Collapsed && GetVisibility() != ESlateVisibility::Hidden;
}
