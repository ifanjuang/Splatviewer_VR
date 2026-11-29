# Run inside Unreal Editor with PythonScriptPlugin and EditorScriptingUtilities enabled.
import unreal

MAP = "/Game/Maps/RendererLab"
levels = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem)
if unreal.EditorAssetLibrary.does_asset_exist(MAP):
    raise RuntimeError("RendererLab already exists; refusing to overwrite")
unreal.EditorAssetLibrary.make_directory("/Game/Maps")
if not levels.new_level(MAP):
    raise RuntimeError("Cannot create RendererLab")
cube = unreal.load_asset("/Engine/BasicShapes/Cube.Cube")
if not cube:
    raise RuntimeError("Engine calibration cube unavailable")

def block(label, location, scale):
    actor = actors.spawn_actor_from_class(unreal.StaticMeshActor, unreal.Vector(*location))
    actor.set_actor_label(label)
    actor.static_mesh_component.set_static_mesh(cube)
    actor.set_actor_scale3d(unreal.Vector(*scale))
    return actor

block("Floor_10m", (0, 0, -5), (10, 10, .1))
block("Calibration_1m", (200, -200, 50), (1, 1, 1))
block("Depth_occluder", (250, 150, 100), (.15, 1.5, 2))
for i in range(-5, 6):
    block("Grid_X_%d" % i, (i*100, 0, .5), (.015, 10, .01))
    block("Grid_Y_%d" % i, (0, i*100, .5), (10, .015, .01))
start = actors.spawn_actor_from_class(unreal.PlayerStart, unreal.Vector(-400, 0, 170))
start.set_actor_label("DesktopStart")
light = actors.spawn_actor_from_class(unreal.DirectionalLight, unreal.Vector(0,0,500), unreal.Rotator(-45,0,0))
light.set_actor_label("CalibrationLight")
if not levels.save_current_level():
    raise RuntimeError("Cannot save RendererLab")
unreal.log("RendererLab saved: " + MAP)
