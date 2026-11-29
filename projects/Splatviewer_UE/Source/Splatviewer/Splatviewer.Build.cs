using UnrealBuildTool;
public class Splatviewer : ModuleRules {
 public Splatviewer(ReadOnlyTargetRules Target) : base(Target) {
  PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
  PublicDependencyModuleNames.AddRange(new string[] {"Core","CoreUObject","Engine","InputCore","EnhancedInput","HeadMountedDisplay"});
 }
}
