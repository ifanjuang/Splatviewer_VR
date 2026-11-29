using UnrealBuildTool;
using System.IO;
public class Splatviewer : ModuleRules {
 public Splatviewer(ReadOnlyTargetRules Target) : base(Target) {
  PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
  PublicDependencyModuleNames.AddRange(new string[] {"Core","CoreUObject","Engine","InputCore","EnhancedInput","HeadMountedDisplay","XRBase","RenderCore"});
  bool HasGuwinston = File.Exists(Path.Combine(ModuleDirectory,"..","..","Plugins","GaussianSplattingRenderer","GaussianSplattingRenderer.uplugin"));
  PublicDefinitions.Add("SPLATVIEWER_WITH_GUWINSTON=" + (HasGuwinston ? "1" : "0"));
  if (HasGuwinston) PrivateDependencyModuleNames.Add("GaussianSplatting");
 }
}
