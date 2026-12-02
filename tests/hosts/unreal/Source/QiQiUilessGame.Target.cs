// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

using UnrealBuildTool;
using System.Collections.Generic;

public class QiQiUilessGameTarget : TargetRules
{
    public QiQiUilessGameTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V5;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_5;
        ExtraModuleNames.Add("QiQiUilessGame");
    }
}
