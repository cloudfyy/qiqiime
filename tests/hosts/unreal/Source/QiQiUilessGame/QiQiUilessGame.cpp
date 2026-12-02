// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

#include "QiQiUilessGame.h"

#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/GenericWindow.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Modules/ModuleManager.h"
#include "Widgets/SWindow.h"

namespace {

struct KeyMapping {
    FKey key;
    uint32 virtual_key;
};

const TArray<KeyMapping>&
KeyMappings() {
    static const TArray<KeyMapping>
        mappings{
            {EKeys::A, 0x41},
            {EKeys::B, 0x42},
            {EKeys::C, 0x43},
            {EKeys::D, 0x44},
            {EKeys::E, 0x45},
            {EKeys::F, 0x46},
            {EKeys::G, 0x47},
            {EKeys::H, 0x48},
            {EKeys::I, 0x49},
            {EKeys::J, 0x4A},
            {EKeys::K, 0x4B},
            {EKeys::L, 0x4C},
            {EKeys::M, 0x4D},
            {EKeys::N, 0x4E},
            {EKeys::O, 0x4F},
            {EKeys::P, 0x50},
            {EKeys::Q, 0x51},
            {EKeys::R, 0x52},
            {EKeys::S, 0x53},
            {EKeys::T, 0x54},
            {EKeys::U, 0x55},
            {EKeys::V, 0x56},
            {EKeys::W, 0x57},
            {EKeys::X, 0x58},
            {EKeys::Y, 0x59},
            {EKeys::Z, 0x5A},
            {EKeys::Zero, 0x30},
            {EKeys::One, 0x31},
            {EKeys::Two, 0x32},
            {EKeys::Three, 0x33},
            {EKeys::Four, 0x34},
            {EKeys::Five, 0x35},
            {EKeys::Six, 0x36},
            {EKeys::Seven, 0x37},
            {EKeys::Eight, 0x38},
            {EKeys::Nine, 0x39},
            {EKeys::SpaceBar, 0x20},
            {EKeys::Enter, 0x0D},
            {EKeys::BackSpace, 0x08},
            {EKeys::Escape, 0x1B},
            {EKeys::PageUp, 0x21},
            {EKeys::PageDown, 0x22},
            {EKeys::Left, 0x25},
            {EKeys::Up, 0x26},
            {EKeys::Right, 0x27},
            {EKeys::Down, 0x28},
            {EKeys::LeftShift, 0x10},
            {EKeys::RightShift, 0x10},
            {EKeys::LeftControl, 0x11},
            {EKeys::RightControl, 0x11},
            {EKeys::LeftAlt, 0x12},
            {EKeys::RightAlt, 0x12},
            {EKeys::CapsLock, 0x14},
            {EKeys::Subtract, 0xBD},
            {EKeys::Equals, 0xBB},
            {EKeys::LeftBracket, 0xDB},
            {EKeys::RightBracket, 0xDD},
            {EKeys::Semicolon, 0xBA},
            {EKeys::Apostrophe, 0xDE}
        };
    return mappings;
}

constexpr int32
    kInsufficientBuffer =
        -2147024774;

FString
FormatHResult(int32 result) {
    return FString::Printf(
        TEXT("0x%08X"),
        static_cast<uint32>(result));
}

} // namespace

void UQiQiUilessGameInstance::Init() {
    Super::Init();
    state_.struct_size =
        sizeof(QiQiUilessState);
    TryInitialize();
}

void UQiQiUilessGameInstance::OnStart() {
    Super::OnStart();
    TryInitialize();
    if (!ticker_handle_.IsValid()) {
        ticker_handle_ =
            FTSTicker::GetCoreTicker()
                .AddTicker(
                    FTickerDelegate::
                        CreateUObject(
                            this,
                            &UQiQiUilessGameInstance::
                                TickBridge));
    }
}

void UQiQiUilessGameInstance::Shutdown() {
    if (ticker_handle_.IsValid()) {
        FTSTicker::GetCoreTicker()
            .RemoveTicker(
                ticker_handle_);
        ticker_handle_.Reset();
    }
    if (initialized_) {
        last_result_ =
            QiQiUilessShutdown();
        initialized_ = false;
    }
    Super::Shutdown();
}

void UQiQiUilessGameInstance::BeginDestroy() {
    if (ticker_handle_.IsValid()) {
        FTSTicker::GetCoreTicker()
            .RemoveTicker(
                ticker_handle_);
        ticker_handle_.Reset();
    }
    Super::BeginDestroy();
}

bool UQiQiUilessGameInstance::TickBridge(
    float) {
    if (!initialized_) {
        TryInitialize();
        return true;
    }
    ProcessKeyboard();
    RefreshState();
    return true;
}

bool UQiQiUilessGameInstance::TryInitialize() {
    if (initialized_) {
        return true;
    }
    if (!FSlateApplication::
            IsInitialized()) {
        return false;
    }
    const TSharedPtr<SWindow>
        window =
            FSlateApplication::Get()
                .GetActiveTopLevelWindow();
    const TSharedPtr<FGenericWindow>
        native_window =
            window.IsValid()
                ? window->GetNativeWindow()
                : nullptr;
    if (!native_window.IsValid()) {
        return false;
    }
    last_result_ =
        QiQiUilessInitialize(
            native_window
                ->GetOSWindowHandle());
    initialized_ =
        last_result_ >= 0;
    status_ =
        initialized_
            ? TEXT(
                  "TSF UILess session is active.")
            : FString::Printf(
                  TEXT(
                      "TSF initialization failed: %s (stage %u)"),
                  *FormatHResult(
                      last_result_),
                  QiQiUilessGetLastStage());
    return initialized_;
}

void UQiQiUilessGameInstance::RefreshState() {
    QiQiUilessState next{};
    next.struct_size =
        sizeof(QiQiUilessState);
    last_result_ =
        QiQiUilessGetState(&next);
    if (last_result_ < 0) {
        status_ =
            FString::Printf(
                TEXT(
                    "State refresh failed: %s"),
                *FormatHResult(
                    last_result_));
        return;
    }
    state_ = next;
    int32 read_result =
        0;
    context_text_ =
        ReadNativeText(
            false,
            read_result);
    if (read_result < 0) {
        last_result_ =
            read_result;
        status_ =
            TEXT(
                "Context text read failed.");
        return;
    }
    composition_text_ =
        ReadNativeText(
            true,
            read_result);
    if (read_result < 0) {
        last_result_ =
            read_result;
        status_ =
            TEXT(
                "Composition read failed.");
        return;
    }
    candidates_.Reset(
        static_cast<int32>(
            state_
                .candidate_count));
    for (uint32 index = 0;
         index <
         state_.candidate_count;
         ++index) {
        candidates_.Add(
            ReadCandidate(
                index,
                read_result));
        if (read_result < 0) {
            last_result_ =
                read_result;
            status_ =
                TEXT(
                    "Candidate read failed.");
            return;
        }
    }
}

void UQiQiUilessGameInstance::ProcessKeyboard() {
    UWorld* const world =
        GetWorld();
    APlayerController* const
        controller =
            world
                ? world
                      ->GetFirstPlayerController()
                : nullptr;
    if (!controller) {
        return;
    }
    if (controller
            ->WasInputKeyJustPressed(
                EKeys::F1)) {
        last_result_ =
            QiQiUilessSetFocus(1);
        status_ =
            last_result_ >= 0
                ? TEXT(
                      "TSF input focused.")
                : TEXT(
                      "TSF focus failed.");
    }
    if (controller
            ->WasInputKeyJustPressed(
                EKeys::F5)) {
        last_result_ =
            QiQiUilessClearText();
        status_ =
            last_result_ >= 0
                ? TEXT(
                      "Context text cleared.")
                : TEXT(
                      "Context clear failed.");
    }
    if (controller
            ->WasInputKeyJustPressed(
                EKeys::F6)) {
        last_result_ =
            QiQiUilessAbortCandidate();
        status_ =
            last_result_ >= 0
                ? TEXT(
                      "Candidate list aborted.")
                : TEXT(
                      "Candidate abort failed.");
    }
    for (const KeyMapping&
             mapping :
         KeyMappings()) {
        if (controller
                ->WasInputKeyJustPressed(
                    mapping.key)) {
            ProcessKey(
                mapping.virtual_key,
                true);
        }
        if (controller
                ->WasInputKeyJustReleased(
                    mapping.key)) {
            ProcessKey(
                mapping.virtual_key,
                false);
        }
    }
}

void UQiQiUilessGameInstance::ProcessKey(
    uint32 virtual_key,
    bool down) {
    int32 eaten = 0;
    last_result_ =
        down
            ? QiQiUilessProcessKeyDown(
                  virtual_key,
                  1,
                  &eaten)
            : QiQiUilessProcessKeyUp(
                  virtual_key,
                  0xC0000001u,
                  &eaten);
    if (last_result_ >= 0) {
        status_ =
            eaten != 0
                ? TEXT(
                      "QiQiIME consumed the key.")
                : TEXT(
                      "The Unreal game may handle the key.");
    } else {
        status_ =
            FString::Printf(
                TEXT(
                    "Key routing failed: %s"),
                *FormatHResult(
                    last_result_));
    }
}

FString
UQiQiUilessGameInstance::ReadNativeText(
    bool composition,
    int32& output_result) {
    TArray<TCHAR> buffer;
    buffer.SetNumZeroed(1024);
    uint32 required = 0;
    int32 result =
        composition
            ? QiQiUilessGetComposition(
                  buffer.GetData(),
                  static_cast<uint32>(
                      buffer.Num()),
                  &required)
            : QiQiUilessGetText(
                  buffer.GetData(),
                  static_cast<uint32>(
                      buffer.Num()),
                  &required);
    if (result ==
            kInsufficientBuffer ||
        (result >= 0 &&
         required >
             static_cast<uint32>(
                 buffer.Num()))) {
        buffer.SetNumZeroed(
            static_cast<int32>(
                required));
        result =
            composition
                ? QiQiUilessGetComposition(
                      buffer.GetData(),
                      static_cast<uint32>(
                          buffer.Num()),
                      &required)
                : QiQiUilessGetText(
                      buffer.GetData(),
                      static_cast<uint32>(
                          buffer.Num()),
                      &required);
    }
    output_result = result;
    return result >= 0
        ? FString(
              buffer.GetData())
        : FString();
}

FString
UQiQiUilessGameInstance::ReadCandidate(
    uint32 index,
    int32& output_result) {
    TArray<TCHAR> buffer;
    buffer.SetNumZeroed(256);
    uint32 required = 0;
    int32 result =
        QiQiUilessGetCandidate(
            index,
            buffer.GetData(),
            static_cast<uint32>(
                buffer.Num()),
            &required);
    if (result ==
            kInsufficientBuffer ||
        (result >= 0 &&
         required >
             static_cast<uint32>(
                 buffer.Num()))) {
        buffer.SetNumZeroed(
            static_cast<int32>(
                required));
        result =
            QiQiUilessGetCandidate(
                index,
                buffer.GetData(),
                static_cast<uint32>(
                    buffer.Num()),
                &required);
    }
    output_result = result;
    return result >= 0
        ? FString(
              buffer.GetData())
        : FString();
}

void AQiQiUilessHUD::DrawHUD() {
    Super::DrawHUD();
    if (!Canvas) {
        return;
    }
    const UQiQiUilessGameInstance*
        instance =
            GetGameInstance<
                UQiQiUilessGameInstance>();
    if (!instance) {
        return;
    }
    const float left = 36.0f;
    const float top = 36.0f;
    const float width =
        FMath::Max(
            420.0f,
            Canvas->ClipX - 72.0f);
    const float height =
        360.0f;
    DrawRect(
        FLinearColor(
            0.015f,
            0.035f,
            0.06f,
            0.94f),
        left,
        top,
        width,
        height);
    UFont* const font =
        GEngine
            ? GEngine
                  ->GetMediumFont()
            : nullptr;
    if (!font) {
        return;
    }
    float y = top + 18.0f;
    DrawText(
        TEXT(
            "QiQiIME Unreal UILess host"),
        FLinearColor::White,
        left + 18.0f,
        y,
        font,
        1.45f);
    y += 42.0f;
    DrawText(
        TEXT(
            "Select QiQi Wubi 86, then type a Wubi code. "
            "Candidates below are rendered by Unreal."),
        FLinearColor(
            0.82f,
            0.88f,
            0.93f),
        left + 18.0f,
        y,
        font,
        1.0f);
    y += 42.0f;
    DrawText(
        FString::Printf(
            TEXT("Context: %s"),
            *instance
                 ->ContextText()),
        FLinearColor::White,
        left + 18.0f,
        y,
        font,
        1.0f);
    y += 34.0f;
    DrawText(
        FString::Printf(
            TEXT("Composition: %s"),
            *instance
                 ->CompositionText()),
        FLinearColor(
            0.55f,
            0.9f,
            1.0f),
        left + 18.0f,
        y,
        font,
        1.0f);
    y += 42.0f;
    const QiQiUilessState&
        state =
            instance->State();
    const uint32 start =
        FMath::Min(
            state
                .current_page_start,
            static_cast<uint32>(
                instance
                    ->Candidates()
                    .Num()));
    const uint32 end =
        FMath::Min(
            state
                .current_page_end,
            static_cast<uint32>(
                instance
                    ->Candidates()
                    .Num()));
    for (uint32 index = start;
         index < end;
         ++index) {
        const bool selected =
            index ==
            state
                .selected_index;
        DrawText(
            FString::Printf(
                TEXT("%s%d. %s"),
                selected
                    ? TEXT("> ")
                    : TEXT(""),
                static_cast<
                    int32>(
                    index -
                    start +
                    1),
                *instance
                    ->Candidates()
                          [static_cast<
                              int32>(
                              index)]),
            selected
                ? FLinearColor(
                      1.0f,
                      0.86f,
                      0.35f)
                : FLinearColor::
                      White,
            left + 18.0f,
            y,
            font,
            1.1f);
        y += 30.0f;
    }
    y = top + height - 72.0f;
    DrawText(
        FString::Printf(
            TEXT(
                "Page %u/%u  "
                "Begin/Update/End %u/%u/%u"),
            state.page_count == 0
                ? 0
                : state
                        .current_page +
                      1,
            state.page_count,
            state.begin_count,
            state.update_count,
            state.end_count),
        FLinearColor(
            0.72f,
            0.78f,
            0.82f),
        left + 18.0f,
        y,
        font,
        0.95f);
    y += 28.0f;
    const FString status_line =
        FString::Printf(
            TEXT(
                "%s  HRESULT %s  UI %s"),
            *instance->Status(),
            *FormatHResult(
                instance->LastResult()),
            *FormatHResult(
                state
                    .last_ui_hresult));
    DrawText(
        status_line,
        FLinearColor(
            0.72f,
            0.78f,
            0.82f),
        left + 18.0f,
        y,
        font,
        0.95f);
}

AQiQiUilessGameMode::AQiQiUilessGameMode() {
    HUDClass =
        AQiQiUilessHUD::StaticClass();
    DefaultPawnClass =
        nullptr;
}

IMPLEMENT_PRIMARY_GAME_MODULE(
    FDefaultGameModuleImpl,
    QiQiUilessGame,
    "QiQiUilessGame");
