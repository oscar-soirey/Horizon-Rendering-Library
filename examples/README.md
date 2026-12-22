# HRL examples

Built with the library:

```
cmake -S . -B build -DHRL_BUILD_EXAMPLES=ON
cmake --build build --config Release -j
```

The executables are written next to the HRL library, in `build/bin`
(`build/bin/Release` with Visual Studio), and run from there.

| Target | Backend | Content |
|-|-|-|
| `hrl_vulkan_pbr` | Vulkan | Living room with scanned models (glTF): ray traced global illumination, reflections and shadows, automatic exposure, AgX. `--no-rt` for shadow maps, `R` toggles. |
| `hrl_vulkan_nature` | Vulkan | Forest clearing: scanned trees, ferns, shrubs and rocks as GPU culled foliage (LOD, impostors, wind), procedural grass, landscape, soft shadows through the leaves. `--no-rt`, `R` toggles. |
| `hrl_vulkan_village` | Vulkan | Stylized Mediterranean fishing village: pastel houses around a cove, rocks, boats, piazza, turquoise water following the depth (custom surface shaders), terraced hills with trees, cartoon clouds. Viewpoints `1`-`5` (`--view N`), `--rt`, `--volumetric-clouds`, `--no-gi`. No external resource. |
| `hrl_vulkan_heaven` | Vulkan | Dark, heavy, smoke filled forest: the programmable render pipeline and the Heaven style of `src/extras` (froxel volumetrics, ray marched smoke, lens and grade). Cinematic camera (`C` free camera), `H` toggles the style, `--set name=value`, `--debug noise\|media\|smoke`. No external resource. |
| `hrl_editor` | Vulkan | Small scene editor with a [Raven](https://github.com/oscar-soirey/Raven) interface: add, select, move, duplicate and delete objects, edit their material, lighting, save / load. See below. |
| `hrl_gl_showcase` | OpenGL 3.3 | Full feature tour (FBX, landscape, VFX, widgets, GI) |
| `hrl_gl_minimal` | OpenGL 3.3 | Smaller 3D scene |
| `hrl_gl_vfx` | OpenGL 3.3 | Particle systems |
| `hrl_gl_voxel` | OpenGL 3.3 | 2D voxel world |
| `hrl_gl_widgets` | OpenGL 3.3 | UI widgets |

## Scene editor (`hrl_editor`)

Raven is downloaded at configure time (pinned commit, `HRL_RAVEN_GIT_TAG`); pass
`-DHRL_RAVEN_DIR=<path>` to use a local checkout instead. Windows and Linux (X11 / Wayland).

The Raven `<Viewport>` owns a native child window; HRL creates its Vulkan surface and
swapchain on it (`examples/editor/native_surface.cpp`) and renders there with its own
device. The editor only uses the public API of HRL (`hrl.h`, `hrl_vulkan.h`).

| Input (3D view) | Action |
|---|---|
| left click / left drag | select / move on the horizontal plane (Shift: up and down) |
| right button + mouse, W A S D Q E | look around, fly (Shift: faster) |
| wheel, F, Delete | forward / backward, look at the selection, remove it |
| Ctrl+D, Ctrl+S, Ctrl+O | duplicate, save, load (`hrl_editor_scene.txt` in the working directory) |

Automated run: `HRL_EDITOR_FRAMES=60 HRL_EDITOR_CAPTURE=out hrl_editor` renders 60 frames,
writes `out_scene.png` and `out_ui.ppm`, checks the picking and exits.

## Models of the Vulkan examples

`hrl_vulkan_pbr` and `hrl_vulkan_nature` use models, textures and skies of
[Poly Haven](https://polyhaven.com) (CC0, about 170 MB). CMake downloads them once into
`examples/assets`; by hand: `python examples/fetch_assets.py`. To skip it:
`-DHRL_EXAMPLES_FETCH_ASSETS=OFF`. The programs look for the folder `assets` next to the executable,
in the folders above it (`assets` or `examples/assets`), in the working directory, then in the
sources they were built from; the environment variable `HRL_EXAMPLE_ASSETS` chooses another folder.
The Windows archive of the Build workflow contains it. `tools/update_asset_manifest.py` changes the selection.

`--bench` prints the mean time of a frame, `--camera X Y Z PITCH YAW` sets the viewpoint.

## Resources

The OpenGL examples read their textures, models and fonts from
`examples/assets` (the program changes its working directory to it at start).
This folder is not versioned (about 150 MB); it holds:

```
skeletal.fbx  model.fbx  FiraCode-Regular.ttf  FiraCode-Bold.ttf  skydome.jpg
heightmap700.jpg  MorningSkyHDRI011B_12K_TONEMAPPED.jpg
wall/Rock064_4K-JPG_*.jpg  floor/Tiles086_1K-JPG_*.jpg
```
