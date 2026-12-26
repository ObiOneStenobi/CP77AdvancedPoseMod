"""Builds the Scene tab list (scene_props.txt) from the game's own .ent templates, without characters.

Input: a folder with the .ent files extracted from the game archives and serialized to JSON next to them
(WolvenKit.CLI unbundle -w "*.ent", then convert serialize on the same folder), see tools\\scene_props_list.ps1.
A template is left out when:
  - its path is under a "characters\\" folder or the file is "player_*" (same rule as SceneProps::IsAllowed);
  - the entity is a puppet (NPCPuppet, PlayerPuppet, gamePuppet...): NPCs placed by quests and the open world;
  - an appearance comes from a "characters\\" folder, an animated component uses a character rig or a skinned mesh
    is a character's (bodies made of plain entities);
  - it is an instanced crowd (entInstancedAnimationComponent: stadium and street crowds);
  - it is a game system (world map, UI previews, cameras, Photo Mode's light, debug spawners, covers...): the world
    map crashed the game;
  - it is a whole vehicle (vehicle* entity classes): an AV drone crashed the game;
  - its class is not a plain one (PLAIN_TYPES): devices, doors, lights, loot... run by game systems like the crashes,
    weapons and dropped items (they read their own item record, missing here);
  - a component belongs to a game system (RISKY_COMPONENTS and the device "...Controller"s): vehicles, AI, movement,
    inventories, turrets, elevators... (a prop created from its template alone has no TweakDB record, and the crashes
    of 20/11 were reads of a missing record);
  - it has nothing to see (no mesh, particles, decal, light or appearance);
  - it could not be read.
Usage: python -I scene_props_list.py <extracted folder> <output scene_props.txt> [report.txt]
"""

import json
import os
import sys
from collections import Counter


def is_character_path(lower):
    file = lower.rsplit("\\", 1)[-1]
    return "characters\\" in lower or file.startswith("player_")


def depot(value):
    try:
        return value["DepotPath"]["$value"].lower()
    except (KeyError, TypeError):
        return ""


# Game systems, not props: the world map (a second one crashed the game, test 20/11), UI previews, Photo Mode's own
# camera and light, debug spawners, AI covers, metro station markers.
SYSTEM_TYPES = {
    "gameuiWorldMapGameObject", "gameuiEntityPreviewGameObject", "gamePhotomodeLightObject", "dbgSpawner",
    "gameCoverObject", "NcartStationMarker",
}
# Entity classes kept (plain objects, no game system behind them).
PLAIN_TYPES = {"entEntity", "gameObject", "gameItemObject", "entGameEntity"}
# Components run by game systems that expect a complete character, vehicle or device.
RISKY_COMPONENTS = {
    "vehicleController", "vehicleChassisComponent", "vehicleVehicleMountableComponent", "vehicleVehicleCustomization",
    "vehicleTPPCameraComponent", "CarComponent", "VehicleComponent", "gameaudioVehicleAudioComponent",
    "AIVehicleAgent", "AIVehicleCoversComponent", "AIHumanComponent", "AISignalHandlerComponent",
    "AIOffMeshConnectionComponent", "moveComponent", "movePoliciesComponent", "CrowdMemberBaseComponent",
    "SquadMemberBaseComponent", "gameSquadMemberComponent", "gameInventory", "gameWeakspotComponent",
    "gameHitRepresentationComponent", "gameDismembermentComponent", "gameHumanoidBody", "gamePuppetMountableComponent",
    "gameOccupantSlotComponent", "gameSimpleOccupantSlotSpawner", "gameObjectCarrierComponent", "gameAttachmentSlots",
    "gameprojectileSpawnComponent", "gameprojectileComponent", "gameSourceShootComponent", "gameTargetShootComponent",
    "gameEntitySpawnerComponent", "gameMovingPlatform", "gameEntityStubComponent",
    "gameEntityStubComponentPlacedProxy", "gameStatusEffectComponent", "gameEthnicityComponent",
    "gameTPPCameraComponent", "senseVisibleObjectComponent", "entCorpseComponent", "entRagdollComponent",
    "NPCStatesComponent", "CombatHUDManager", "ReactionManagerComponent", "HitReactionComponent",
    "gameuiCharacterCustomizationPersonalLinkController", "gameMasterDeviceComponent",
}
# Components that render to a texture or drive the UI's cameras.
SYSTEM_COMPONENTS = {"entRenderToTextureCameraComponent", "gameuiHolocallCameraComponent"}
# Something to see: meshes, particles, decals, lights (or an appearance, checked apart).
VISIBLE = ("MeshComponent", "ParticlesComponent", "DecalComponent", "LightComponent", "DestructionComponent",
           "ClothComponent")


def is_risky(types):
    """The entity's components include one run by a game system."""
    return any(t in RISKY_COMPONENTS or t.endswith("Controller") for t in types)


def classify(path):
    """Returns (keep, reason, root type)."""
    try:
        with open(path, encoding="utf-8") as f:
            data = json.load(f)
        root = data["Data"]["RootChunk"]
        chunks = root["compiledData"]["Data"].get("Chunks", [])
    except Exception:  # noqa: BLE001 - any unreadable template is left out
        return False, "unreadable", ""
    kind = chunks[0].get("$type", "") if chunks else ""
    if "Puppet" in kind:
        return False, "puppet", kind
    types = [chunk.get("$type", "") for chunk in chunks]
    camera = "Camera" in kind and kind != "SurveillanceCamera"  # security cameras are devices with a mesh
    if kind in SYSTEM_TYPES or camera or any(t in SYSTEM_COMPONENTS for t in types):
        return False, "game system", kind
    # Whole vehicles (physics, AI, mounting): an AV drone crashed the game (test 20/11). Their parts (entEntity under
    # vehicles\) stay.
    if kind.startswith("vehicle"):
        return False, "vehicle", kind
    # Only plain classes: every crash so far (player, world map, AV drone) came from a class run by a game system,
    # 0.1-0.2 s after it was created alone (a read near address 0). Devices, doors, lights, loot... are left out too.
    if kind not in PLAIN_TYPES:
        return False, "special class", kind
    if is_risky(types[1:]):
        return False, "game system component", kind
    if not (root.get("appearances") or []) and not any(v in t for t in types for v in VISIBLE):
        return False, "nothing visible", kind
    for appearance in root.get("appearances", []) or []:
        if "\\characters\\" in "\\" + depot(appearance.get("appearanceResource")):
            return False, "character appearance", kind
    for chunk in chunks:
        ctype = chunk.get("$type", "")
        if ctype == "entInstancedAnimationComponent":
            return False, "crowd", kind
        if ctype == "entAnimatedComponent" and "\\characters\\" in "\\" + depot(chunk.get("rig")):
            return False, "character rig", kind
        if "SkinnedMeshComponent" in ctype and "\\characters\\" in "\\" + depot(chunk.get("mesh")):
            return False, "character mesh", kind
    return True, "", kind


def main():
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    source, output = sys.argv[1], sys.argv[2]
    report = sys.argv[3] if len(sys.argv) > 3 else None
    kept, reasons, kinds, left = [], Counter(), Counter(), []
    for folder, _, files in os.walk(source):
        for name in files:
            if not name.lower().endswith(".ent"):
                continue
            full = os.path.join(folder, name)
            rel = os.path.relpath(full, source)
            lower = rel.lower()
            if is_character_path(lower):
                reasons["characters folder"] += 1
                continue
            json_path = full + ".json"
            if not os.path.isfile(json_path):
                reasons["unreadable"] += 1
                left.append(f"unreadable\t{rel}")
                continue
            keep, reason, kind = classify(json_path)
            if keep:
                kept.append(rel)
                kinds[kind] += 1
            else:
                reasons[reason] += 1
                left.append(f"{reason}\t{kind}\t{rel}")
    kept.sort(key=str.lower)
    with open(output, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(kept) + "\n")
    print(f"kept {len(kept)}, left out {sum(reasons.values())}: " +
          ", ".join(f"{k} {v}" for k, v in reasons.most_common()))
    if report:
        with open(report, "w", encoding="utf-8", newline="\n") as f:
            f.write("# kept by entity type\n")
            f.writelines(f"{v}\t{k}\n" for k, v in kinds.most_common())
            f.write("# left out\n")
            f.writelines(line + "\n" for line in sorted(left, key=str.lower))
    return 0


if __name__ == "__main__":
    sys.exit(main())
