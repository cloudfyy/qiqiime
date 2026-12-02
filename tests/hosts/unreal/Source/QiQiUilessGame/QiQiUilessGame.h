// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "QiQiUilessApi.h"

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"

#include "QiQiUilessGame.generated.h"

UCLASS()
class QIQIUILESSGAME_API UQiQiUilessGameInstance final
    : public UGameInstance {
    GENERATED_BODY()

public:
    virtual void Init() override;
    virtual void OnStart() override;
    virtual void Shutdown() override;
    virtual void BeginDestroy() override;

    const QiQiUilessState& State() const {
        return state_;
    }

    const FString& ContextText() const {
        return context_text_;
    }

    const FString& CompositionText() const {
        return composition_text_;
    }

    const TArray<FString>& Candidates() const {
        return candidates_;
    }

    const FString& Status() const {
        return status_;
    }

    int32 LastResult() const {
        return last_result_;
    }

private:
    bool TryInitialize();
    void RefreshState();
    void ProcessKeyboard();
    void ProcessKey(uint32 virtual_key, bool down);
    bool TickBridge(float delta_seconds);
    static FString ReadNativeText(
        bool composition,
        int32& result);
    static FString ReadCandidate(
        uint32 index,
        int32& result);

    QiQiUilessState state_{};
    TArray<FString> candidates_;
    FString context_text_;
    FString composition_text_;
    FString status_ =
        TEXT("Bridge not initialized.");
    int32 last_result_ = 0;
    bool initialized_ = false;
    FDelegateHandle ticker_handle_;
};

UCLASS()
class QIQIUILESSGAME_API AQiQiUilessHUD final
    : public AHUD {
    GENERATED_BODY()

public:
    virtual void DrawHUD() override;
};

UCLASS()
class QIQIUILESSGAME_API AQiQiUilessGameMode final
    : public AGameModeBase {
    GENERATED_BODY()

public:
    AQiQiUilessGameMode();
};
