// Copyright Daniel Raquel. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "InteractionPromptWidget.generated.h"

class UBorder;
class UInteractableComponent;
class UHorizontalBox;
class UImage;
class UTextBlock;
class USpacer;
class UOverlay;

/**
 * Interaction prompt widget ("Press E to Pick Up").
 *
 * Shows/hides based on whether the player's InteractionComponent
 * has a target. Reads the first FInteractionOption's
 * DisplayText for the action label, and sits on screen at the targeted
 * interaction point (an actor may carry several points, and the prompt says which one the key would use).
 */
UCLASS(BlueprintType, Blueprintable)
class INTERACTIONPLUGIN_API UInteractionPromptWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	// --- Style ---

	/** Background brush for the prompt container. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FSlateBrush PromptBackgroundBrush;

	/** Brush for the key icon frame (the button shape behind "E"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FSlateBrush KeyIconBrush;

	/** Background tint color. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FLinearColor PromptBackgroundTint = FLinearColor(0.02f, 0.02f, 0.05f, 0.8f);

	/** Color for the action text (e.g., "Pick Up"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FLinearColor ActionTextColor = FLinearColor::White;

	/** Color for the key text (e.g., "E"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FLinearColor KeyTextColor = FLinearColor::White;

	/** Font for the action text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FSlateFontInfo ActionTextFont;

	/** Font for the key label. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FSlateFontInfo KeyTextFont;

	/** Default key label text. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Style")
	FText DefaultKeyText = NSLOCTEXT("InteractionPrompt", "DefaultKey", "E");

	// --- Placement ---

	/** Follow the targeted point on screen; off = stay at FallbackAnchor. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Placement")
	bool bFollowPoint = true;

	/** Where the prompt sits (a fraction of the viewport) when it does not follow, or the point cannot be projected (it is behind the camera). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Placement")
	FVector2D FallbackAnchor = FVector2D(0.5, 0.7);

	/** Pixels from the point's projection to the prompt's centre (up is negative). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Placement")
	FVector2D ScreenOffset = FVector2D(0.0, -48.0);

	/** The prompt's centre is kept this many pixels inside the viewport's edges. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "InteractionPrompt|Placement")
	float EdgePadding = 64.0f;

	/**
	 * A place on screen kept inside a viewport.
	 * @param Position     The place
	 * @param ViewportSize The viewport's size, in the same units
	 * @param InsidePadding How far inside the viewport's edges the result stays (the widget's own is EdgePadding)
	 * @return Position clamped so it lies at least InsidePadding inside the viewport; on an axis where the viewport is
	 *         smaller than twice the padding, the viewport's centre
	 */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "InteractionPrompt|Placement")
	static FVector2D ClampToViewport(FVector2D Position, FVector2D ViewportSize, float InsidePadding);

	// --- API ---

	/**
	 * Show the prompt for an interaction point: the text is the first option the point offers this player.
	 * @param Point The point; null, or a point with no option for this player, hides the prompt
	 */
	UFUNCTION(BlueprintCallable, Category = "InteractionPrompt")
	void ShowPromptForPoint(UInteractableComponent* Point);

	/**
	 * Show the prompt with a text of its own and no point: at FallbackAnchor, with the key's label (a seated player's
	 * "Get out"). The next ShowPromptForPoint replaces it and HidePrompt ends it.
	 * @param Text The action's text; empty hides the prompt
	 */
	UFUNCTION(BlueprintCallable, Category = "InteractionPrompt")
	void ShowPromptText(const FText& Text);

	/** Hide the prompt. */
	UFUNCTION(BlueprintCallable, Category = "InteractionPrompt")
	void HidePrompt();

	/** Returns true if the prompt is currently visible. */
	UFUNCTION(BlueprintCallable, BlueprintPure, Category = "InteractionPrompt")
	bool IsPromptVisible() const;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
	void BuildWidgetTree();

	/** Put the prompt at the shown point's place on screen (offset and clamped), or at the fallback place. */
	void UpdatePlacement();

	/** The point the prompt is shown for; the prompt hides when it dies. */
	TWeakObjectPtr<UInteractableComponent> ShownPoint;

	/** The prompt shows a text of its own (ShowPromptText): no point to follow, none whose death hides it. */
	bool bShowsOwnText = false;

	UPROPERTY()
	TObjectPtr<UBorder> RootBorder;

	UPROPERTY()
	TObjectPtr<UTextBlock> KeyLabel;

	UPROPERTY()
	TObjectPtr<UTextBlock> ActionLabel;
};
