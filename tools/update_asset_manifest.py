#!/usr/bin/env python3
"""Writes examples/assets.json: the Poly Haven assets of the examples (CC0).

Run it only to change the selection; users run examples/fetch_assets.py.
"""
import json
import pathlib
import urllib.request

API = "https://api.polyhaven.com/files/"
MODELS = {  # name: resolution of the textures
    # Interior
    "ArmChair_01": "2k", "modern_coffee_table_01": "1k", "marble_bust_01": "2k", "Camera_01": "2k",
    "potted_plant_02": "1k", "ceramic_vase_01": "1k", "ceramic_vase_02": "1k",
    "desk_lamp_arm_01": "1k", "fancy_picture_frame_01": "1k", "side_table_01": "1k", "tea_set_01": "1k",
    "vintage_cabinet_01": "2k", "Ukulele_01": "1k",
    # Forest
    "island_tree_02": "1k", "fern_02": "1k", "boulder_01": "2k", "namaqualand_boulder_02": "2k",
    "rock_moss_set_01": "2k", "dead_tree_trunk_02": "2k", "tree_stump_01": "2k", "shrub_02": "1k",
    # Village
    "namaqualand_boulder_03": "2k", "namaqualand_boulder_05": "2k", "namaqualand_boulder_06": "2k",
    "street_lamp_01": "1k", "outdoor_table_chair_set_01": "1k", "wine_barrel_01": "1k", "wooden_crate_01": "1k",
    "potted_plant_01": "1k", "planter_box_01": "1k", "lifebuoy": "1k", "shrub_04": "1k", "searsia_lucida": "1k",
    # Heaven
    "dead_tree_trunk": "2k", "dead_quiver_trunk": "1k", "dry_branches_medium_01": "1k", "root_cluster_01": "1k",
    "grass_medium_02": "1k", "gothic_statue": "1k",
}
TEXTURES = {
    "herringbone_parquet": "2k", "white_plaster_02": "1k", "brown_mud_leaves_01": "2k",
    # Village
    "painted_plaster_wall": "2k", "rustic_stone_wall_02": "2k", "clay_roof_tiles_02": "2k", "roof_09": "2k",
    "cobblestone_floor_08": "2k", "white_sandstone_blocks_02": "1k", "weathered_brown_planks": "1k", "rough_linen": "1k",
    "forrest_ground_01": "2k", "aerial_rocks_02": "2k", "coast_sand_01": "1k",
    # Heaven
    "bark_willow_02": "2k",
}
# Opacity of the leaves, not in the glTF version: map of the API.
ALPHA = {"fern_02": "Alpha", "shrub_02": "Alpha", "island_tree_02": "leaves_alpha", "potted_plant_02": "leaves_alpha",
         "potted_plant_01": "leaves_alpha", "shrub_04": "Alpha", "searsia_lucida": "Alpha", "grass_medium_02": "Alpha"}
MAPS = {"Diffuse": "diff", "nor_gl": "nor_gl", "arm": "arm"}
HDRIS = {"kloofendal_48d_partly_cloudy_puresky": "2k", "belfast_sunset_puresky": "2k", "photo_studio_loft_hall": "2k"}


def files_of(name):
    request = urllib.request.Request(API + name, headers={"User-Agent": "HRL-examples"})
    return json.load(urllib.request.urlopen(request, timeout=60))


def entry(path, info):
    return {"path": path, "url": info["url"], "md5": info["md5"], "size": info["size"]}


def main():
    out = []
    for name, res in MODELS.items():
        files = files_of(name)
        if "gltf" not in files:
            raise SystemExit(f"{name}: no glTF version")
        gltf = files["gltf"][res]["gltf"]
        out.append(entry(f"models/{name}/{name}.gltf", gltf))
        if name in ALPHA:
            out.append(entry(f"models/{name}/alpha.jpg", files[ALPHA[name]][res]["jpg"]))
        out += [entry(f"models/{name}/{path}", info) for path, info in sorted(gltf["include"].items())]
    for name, res in TEXTURES.items():
        maps = files_of(name)
        out += [entry(f"textures/{name}/{short}.jpg", maps[key][res]["jpg"]) for key, short in MAPS.items()]
    for name, res in HDRIS.items():
        out.append(entry(f"hdri/{name}.hdr", files_of(name)["hdri"][res]["hdr"]))
    target = pathlib.Path(__file__).resolve().parent.parent / "examples" / "assets.json"
    target.write_text(json.dumps({"license": "CC0 1.0, https://polyhaven.com", "files": out}, indent=1) + "\n")
    print(f"{len(out)} files, {sum(f['size'] for f in out) / 1e6:.0f} MB")


if __name__ == "__main__":
    main()
