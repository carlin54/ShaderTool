# ShaderTool gallery

Every animation below was rendered by ShaderTool itself from the bundled examples (**Examples** menu), using the headless renderer: `ShaderTool --render <project.json> --out <file.webp>`. Mesh examples use the [Stanford bunny](../models/README.md) with a simulated mouse drag orbiting the camera. Regenerate with `python3 scripts/render_gallery.py` (see the script header for requirements).

These renders were produced in software (Mesa lavapipe), including the ray-tracing ones, which use `VK_KHR_ray_tracing_pipeline` exactly as on a GPU.

## Ray tracing (bunny)

<table>
<tr><td align="center"><img src="gallery/rt_mesh_shadows_reflections.webp" width="270" alt="RT: shadows & reflections"><br><sub><b>RT: shadows & reflections</b><br><code>rt/mesh_shadows_reflections.json</code></sub></td><td align="center"><img src="gallery/rt_mesh_glass.webp" width="270" alt="RT: glass refraction"><br><sub><b>RT: glass refraction</b><br><code>rt/mesh_glass.json</code></sub></td></tr>
</table>

## Fur & lighting (bunny)

<table>
<tr><td align="center"><img src="gallery/lighting_fur.webp" width="270" alt="Fur (shell texturing)"><br><sub><b>Fur (shell texturing)</b><br><code>lighting/fur.json</code></sub></td><td align="center"><img src="gallery/lighting_phong.webp" width="270" alt="Phong"><br><sub><b>Phong</b><br><code>lighting/phong.json</code></sub></td><td align="center"><img src="gallery/lighting_toon.webp" width="270" alt="Toon / cel + outline"><br><sub><b>Toon / cel + outline</b><br><code>lighting/toon.json</code></sub></td></tr>
<tr><td align="center"><img src="gallery/lighting_rim_light.webp" width="270" alt="Rim light"><br><sub><b>Rim light</b><br><code>lighting/rim_light.json</code></sub></td><td align="center"><img src="gallery/lighting_matcap.webp" width="270" alt="Matcap"><br><sub><b>Matcap</b><br><code>lighting/matcap.json</code></sub></td><td align="center"><img src="gallery/lighting_normals.webp" width="270" alt="Normals"><br><sub><b>Normals</b><br><code>lighting/normals.json</code></sub></td></tr>
<tr><td align="center"><img src="gallery/lighting_wireframe.webp" width="270" alt="Wireframe"><br><sub><b>Wireframe</b><br><code>lighting/wireframe.json</code></sub></td><td align="center"><img src="gallery/lighting_multi_light.webp" width="270" alt="Multi-light"><br><sub><b>Multi-light</b><br><code>lighting/multi_light.json</code></sub></td><td align="center"><img src="gallery/lighting_orbit_light.webp" width="270" alt="Orbiting light"><br><sub><b>Orbiting light</b><br><code>lighting/orbit_light.json</code></sub></td></tr>
<tr><td align="center"><img src="gallery/lighting_dynamic_point_light.webp" width="270" alt="Dynamic point light"><br><sub><b>Dynamic point light</b><br><code>lighting/dynamic_point_light.json</code></sub></td></tr>
</table>

## Tessellation (bunny)

<table>
<tr><td align="center"><img src="gallery/tessellation_displacement.webp" width="270" alt="Displacement"><br><sub><b>Displacement</b><br><code>tessellation/displacement.json</code></sub></td><td align="center"><img src="gallery/tessellation_pn_triangles.webp" width="270" alt="PN-triangles"><br><sub><b>PN-triangles</b><br><code>tessellation/pn_triangles.json</code></sub></td><td align="center"><img src="gallery/tessellation_adaptive_lod.webp" width="270" alt="Adaptive LOD"><br><sub><b>Adaptive LOD</b><br><code>tessellation/adaptive_lod.json</code></sub></td></tr>
</table>

## Ray tracing (built-in scene)

<table>
<tr><td align="center"><img src="gallery/rt_procedural_geo.webp" width="270" alt="Procedural sphere (intersection shader)"><br><sub><b>Procedural sphere (intersection shader)</b><br><code>rt/procedural_geo.json</code></sub></td><td align="center"><img src="gallery/rt_anyhit_transparency.webp" width="270" alt="Any-hit transparency"><br><sub><b>Any-hit transparency</b><br><code>rt/anyhit_transparency.json</code></sub></td><td align="center"><img src="gallery/rt_reflections.webp" width="270" alt="Reflections"><br><sub><b>Reflections</b><br><code>rt/reflections.json</code></sub></td></tr>
</table>

## Effects

<table>
<tr><td align="center"><img src="gallery/effects_fire.webp" width="270" alt="Fire"><br><sub><b>Fire</b><br><code>effects/fire.json</code></sub></td><td align="center"><img src="gallery/effects_plasma.webp" width="270" alt="Plasma"><br><sub><b>Plasma</b><br><code>effects/plasma.json</code></sub></td><td align="center"><img src="gallery/effects_water_ripples.webp" width="270" alt="Water ripples"><br><sub><b>Water ripples</b><br><code>effects/water_ripples.json</code></sub></td></tr>
<tr><td align="center"><img src="gallery/effects_starfield.webp" width="270" alt="Starfield"><br><sub><b>Starfield</b><br><code>effects/starfield.json</code></sub></td><td align="center"><img src="gallery/effects_aurora.webp" width="270" alt="Aurora"><br><sub><b>Aurora</b><br><code>effects/aurora.json</code></sub></td><td align="center"><img src="gallery/effects_lava_lamp.webp" width="270" alt="Lava lamp"><br><sub><b>Lava lamp</b><br><code>effects/lava_lamp.json</code></sub></td></tr>
</table>

## Patterns

<table>
<tr><td align="center"><img src="gallery/patterns_sdf_raymarch.webp" width="270" alt="SDF raymarching"><br><sub><b>SDF raymarching</b><br><code>patterns/sdf_raymarch.json</code></sub></td><td align="center"><img src="gallery/patterns_mandelbrot.webp" width="270" alt="Mandelbrot"><br><sub><b>Mandelbrot</b><br><code>patterns/mandelbrot.json</code></sub></td><td align="center"><img src="gallery/patterns_voronoi.webp" width="270" alt="Voronoi"><br><sub><b>Voronoi</b><br><code>patterns/voronoi.json</code></sub></td></tr>
<tr><td align="center"><img src="gallery/patterns_truchet.webp" width="270" alt="Truchet"><br><sub><b>Truchet</b><br><code>patterns/truchet.json</code></sub></td><td align="center"><img src="gallery/patterns_kaleidoscope.webp" width="270" alt="Kaleidoscope"><br><sub><b>Kaleidoscope</b><br><code>patterns/kaleidoscope.json</code></sub></td><td align="center"><img src="gallery/patterns_moire.webp" width="270" alt="Moiré"><br><sub><b>Moiré</b><br><code>patterns/moire.json</code></sub></td></tr>
</table>

## Post-processing & blending

<table>
<tr><td align="center"><img src="gallery/postprocess_crt.webp" width="270" alt="CRT"><br><sub><b>CRT</b><br><code>postprocess/crt.json</code></sub></td><td align="center"><img src="gallery/postprocess_glitch.webp" width="270" alt="Glitch"><br><sub><b>Glitch</b><br><code>postprocess/glitch.json</code></sub></td><td align="center"><img src="gallery/postprocess_chromatic_aberration.webp" width="270" alt="Chromatic aberration"><br><sub><b>Chromatic aberration</b><br><code>postprocess/chromatic_aberration.json</code></sub></td></tr>
<tr><td align="center"><img src="gallery/postprocess_pixelation.webp" width="270" alt="Pixelation"><br><sub><b>Pixelation</b><br><code>postprocess/pixelation.json</code></sub></td><td align="center"><img src="gallery/blend_additive_glow.webp" width="270" alt="Additive glow"><br><sub><b>Additive glow</b><br><code>blend/additive_glow.json</code></sub></td><td align="center"><img src="gallery/blend_transparent_layers.webp" width="270" alt="Transparent layers"><br><sub><b>Transparent layers</b><br><code>blend/transparent_layers.json</code></sub></td></tr>
</table>
