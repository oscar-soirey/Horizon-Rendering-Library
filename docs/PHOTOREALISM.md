# Photorealistic rendering (Vulkan)

![Living room](assets/screenshots/photoreal_room.jpg)
![Forest](assets/screenshots/photoreal_forest.jpg)

Both images are rendered by the examples `hrl_vulkan_pbr` and `hrl_vulkan_nature`.

## Recommended setup

```c
HRL_Vulkan_SetAntiAliasing(HRL_VULKAN_AA_TAA);          // the temporal effects rely on it
HRL_SetSkySphereTexture(scene, hdr);                    // HRL_CreateTexture reads .hdr files
HRL_SetSkySphereEnabled(scene, HRL_TRUE);
HRL_SetEnvironmentMappingEnabled(scene, HRL_TRUE);

if (HRL_Vulkan_IsRayTracingSupported()) {
    HRL_Vulkan_SetRayTracedShadows(HRL_TRUE);
    HRL_SetGlobalIlluminationMethod(scene, HRL_GI_RAY_TRACING); // indirect light and reflections
    HRL_SetGlobalIlluminationEnabled(scene, HRL_TRUE);
}

HRL_id post = HRL_CreateMaterial(HRL_DEFAULT_POST_PROCESS_SHADER);
HRL_MaterialSetInt(post, "autoExposure", 1);
HRL_MaterialSetInt(post, "toneMapper", 1);              // 0 ACES, 1 AgX, 2 Khronos neutral
HRL_CreatePostProcess(viewport, post, 0);
```

Without ray tracing hardware the same scene uses shadow maps, the environment
light and the screen space ambient occlusion. Interiors then lack the light that
bounces from the walls: `HRL_GI_DDGI` gives an approximation of it.

## Models: glTF 2.0

`HRL_LoadGLTF(path)` reads `.gltf` and `.glb` files, `HRL_CreateMeshesFromGLTF`
creates the meshes and `HRL_GetGLTFPrimitive` gives the geometry, for example to
`HRL_AddFoliageMesh`. Not read: animations, skins, compressed geometry (Draco,
meshopt) and KTX2 textures.

## Materials

| Parameter | Type | Effect |
|-|-|-|
| `PackedORM` | int | roughness in green, metallic in blue (glTF, "ARM" textures) |
| `RoughnessFactor`, `MetallicFactor` | float | multiply the textures |
| `NormalStrength`, `UVScale` | float | normal map, repetition of the textures |
| `ClearCoat`, `ClearCoatRoughness` | float | varnish, car paint |
| `Transmission` | float | light through thin surfaces (leaves, fabric) |

## Lights

`HRL_SetLightSize`: angular diameter in degrees of a directional light (0.53, the
sun, by default), radius of the others. It sets the width of the penumbra, with
shadow maps as with ray traced shadows, and the size of the highlights.

A clear sky gives a surface about a fifth of the light of the sun: with an HDR
sky around 0.5 to 1, a sun intensity of 10 to 25 looks natural.

## Post-process parameters

| Parameter | Default | Effect |
|-|-|-|
| `autoExposure` | 0 | exposure from the histogram of the image; `exposure` (stops) is then a correction |
| `exposureMin`, `exposureMax` | -8, 12 | limits, in stops |
| `exposureSpeed` | 2 | speed of the adaptation |
| `toneMapper` | 0 | 0 ACES, 1 AgX, 2 Khronos neutral |
| `focusDistance` | 0 | depth of field, distance in world units (metres), 0: off |
| `fStop` | 2.8 | aperture of a full frame camera |
| `sharpenStrength` | 0 | 0.3 suits the TAA |

## Render settings

`HRL_Vulkan_GetRenderSettings` / `HRL_Vulkan_SetRenderSettings`: ambient
occlusion (radius, intensity), soft shadows, reflections (maximum roughness),
rays per path of the global illumination.

## How it works

1. The forward passes write the direct light and a thin G-buffer: normal and
   roughness, diffuse colour, F0, motion of the objects.
2. Ambient occlusion: GTAO, then an edge-aware filter.
3. Global illumination: one path per pixel at half resolution, accumulated over
   40 frames, then four a-trous passes. A hit point visible in the previous frame
   reuses its light: every further bounce comes for free.
4. Reflections: one GGX ray per pixel for the surfaces smoother than
   `reflection_max_roughness`, accumulated and filtered with their roughness.
5. `indirect.frag` shades the surfaces with these results.
6. Translucent surfaces, TAA, depth of field, exposure, bloom, tone mapping.

## Cost

What to lower first on a slower GPU: `reflections`, then `gi_bounces` to 1, then
the ray traced shadows. The timings have not been measured on real GPUs yet:
the examples show the frame time in their title, and `--bench` prints it.

## Limits

* Skinned meshes are not in the ray traced scene and have no motion of their own
  in the TAA (they follow the camera only).
* Rays see landscapes with the mean colour of their material, and foliage up to
  100 m.
* Translucent surfaces are not refractive.
* Every light is evaluated for every pixel: no clustered culling yet.
