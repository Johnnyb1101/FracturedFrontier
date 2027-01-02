// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class FracturedFrontier : ModuleRules
{
	public FracturedFrontier(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] {
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"EnhancedInput",
			"AIModule",
			"StateTreeModule",
			"GameplayStateTreeModule",
			"UMG",
			"Slate"
		});

		PrivateDependencyModuleNames.Add("SlateCore");

		// Stage the pack icons, headings and both sword poses with the Win64 content.
		RuntimeDependencies.Add("$(ProjectDir)/Content/FracturedFrontier/UI/Inventory/*.png", StagedFileType.UFS);

		PublicIncludePaths.AddRange(new string[] {
			"FracturedFrontier",
			"FracturedFrontier/Variant_Platforming",
			"FracturedFrontier/Variant_Platforming/Animation",
			"FracturedFrontier/Variant_Combat",
			"FracturedFrontier/Variant_Combat/AI",
			"FracturedFrontier/Variant_Combat/Animation",
			"FracturedFrontier/Variant_Combat/Gameplay",
			"FracturedFrontier/Variant_Combat/Interfaces",
			"FracturedFrontier/Variant_Combat/UI",
			"FracturedFrontier/Variant_SideScrolling",
			"FracturedFrontier/Variant_SideScrolling/AI",
			"FracturedFrontier/Variant_SideScrolling/Gameplay",
			"FracturedFrontier/Variant_SideScrolling/Interfaces",
			"FracturedFrontier/Variant_SideScrolling/UI"
		});

		// Uncomment if you are using Slate UI
		// PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore" });

		// Uncomment if you are using online features
		// PrivateDependencyModuleNames.Add("OnlineSubsystem");

		// To include OnlineSubsystemSteam, add it to the plugins section in your uproject file with the Enabled attribute set to true
	}
}
