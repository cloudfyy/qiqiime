// SPDX-FileCopyrightText: 2026 cloudfyy
// SPDX-License-Identifier: GPL-3.0-or-later

using System;
using System.IO;
using UnrealBuildTool;

public class QiQiUilessGame : ModuleRules
{
    public QiQiUilessGame(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[]
        {
            "Core",
            "CoreUObject",
            "Engine",
            "InputCore"
        });
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "ApplicationCore",
            "Slate",
            "SlateCore"
        });

        if (Target.Platform != UnrealTargetPlatform.Win64)
        {
            throw new BuildException(
                "The QiQi UILess host is a Windows x64 test project.");
        }

        string projectRoot = Path.GetFullPath(
            Path.Combine(ModuleDirectory, "..", ".."));
        string bridgeRoot = Path.GetFullPath(
            Path.Combine(ModuleDirectory, "..", "..", "..", "uiless"));
        string bridgeThirdParty = Path.Combine(
            projectRoot, "ThirdParty", "QiQiUiless", "Win64");
        string bridgeLibrary = Path.Combine(
            bridgeThirdParty, "QiQiUilessBridge.lib");
        string bridgeDll = Path.Combine(
            bridgeThirdParty, "QiQiUilessBridge.dll");

        if (!File.Exists(bridgeLibrary) || !File.Exists(bridgeDll))
        {
            throw new BuildException(
                "Build the shared bridge first with tests\\hosts\\uiless\\Build.ps1.");
        }

        PublicIncludePaths.Add(
            Path.Combine(bridgeRoot, "include"));
        PublicAdditionalLibraries.Add(bridgeLibrary);
        RuntimeDependencies.Add(
            "$(BinaryOutputDir)/QiQiUilessBridge.dll",
            bridgeDll);
    }
}
