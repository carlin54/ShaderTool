# Models

| File | Source | Notes |
|------|--------|-------|
| `bunny.obj` | [Stanford 3D Scanning Repository](https://graphics.stanford.edu/data/3Dscanrep/) (Stanford Bunny, Stanford University Computer Graphics Laboratory) | Low-resolution reconstruction, ~2.5k vertices, no normals. Used for the [gallery](../docs/GALLERY.md). Stanford asks that the source be acknowledged and that the model not be used commercially without permission. |
| `teapot.obj` | Utah teapot (Martin Newell, University of Utah, 1975) | No normals. |

ShaderTool also loads `.mtl` materials and glTF 2.0 (`.gltf` / `.glb`). It generates normals and tangents when
a file has none, and by default recentres / rescales every mesh to fit a unit sphere so the example cameras
frame it (turn off with **File → Fit Mesh to View** or `"meshFitToUnitSphere": false`).
