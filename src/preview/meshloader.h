#ifndef MESHLOADER_H
#define MESHLOADER_H

#include <QString>
#include <QStringList>
#include <QVector>

#include <cstdint>

// CPU-side mesh loading shared by the raster preview, the ray-tracing preview and the headless renderer.
//
// Supported formats:
//   * Wavefront OBJ (+ .mtl): v/vt/vn/f, o/g (parts), usemtl/mtllib (materials). Polygons are fan-triangulated.
//     Texture V is flipped on load (OBJ V=0 is the bottom of the image, Vulkan samples row 0 at the top).
//   * glTF 2.0 (.gltf with external or embedded buffers, and binary .glb): every mesh primitive of the default
//     scene (or of every node, when the file has no scene) with node transforms applied; triangles, strips and
//     fans; POSITION, NORMAL, TEXCOORD_0, TANGENT; metallic-roughness materials. Draco / meshopt compressed
//     files are rejected with a message.
//
// Every mesh gets per-vertex normals (generated when missing: smooth for OBJ, flat for glTF as its spec asks)
// and per-vertex tangents (taken from glTF TANGENT, otherwise generated from UVs).

struct MeshMaterial {
    QString name;
    float baseColor[4] = {0.8f, 0.8f, 0.8f, 1.f};
    float emissive[3] = {0.f, 0.f, 0.f};
    float metallic = 0.f;
    float roughness = 0.5f;
    QString baseColorTexture; // path relative to the mesh file, informational (not bound automatically)
};

// A contiguous range of indices drawn with one material (an OBJ o/g/usemtl run, or a glTF primitive).
struct MeshPart {
    QString name;
    uint32_t firstIndex = 0;
    uint32_t indexCount = 0;
    uint32_t material = 0;
};

struct MeshLoadOptions {
    // Recentre on the bounding-box centre and scale uniformly to fit a sphere of radius 1, matching the camera
    // setup of the bundled examples. false keeps the file's own units and placement.
    bool fitToUnitSphere = true;
};

struct MeshData {
    static constexpr int kFloatsPerVertex = 8;   // position xyz, normal xyz, uv
    static constexpr int kFloatsPerTangent = 4;  // tangent xyz, w = bitangent sign (bitangent = cross(N, T) * w)
    static constexpr int kFloatsPerMaterial = 12; // see gpuMaterialData()
    static constexpr int kRasterFloatsPerVertex = 13; // vertices + tangents + material id (uint bits)

    QVector<float> vertices;
    QVector<float> tangents;
    QVector<uint32_t> vertexMaterials;   // material index per vertex
    QVector<uint32_t> indices;           // 3 per triangle
    QVector<uint32_t> triangleMaterials; // material index per triangle
    QVector<MeshPart> parts;
    QVector<MeshMaterial> materials; // never empty after a successful load
    QStringList warnings;

    int vertexCount() const { return int(vertices.size() / kFloatsPerVertex); }
    int triangleCount() const { return int(indices.size() / 3); }
    bool isEmpty() const { return indices.isEmpty(); }

    // Interleaved raster vertex stream, 52 bytes per vertex:
    //   location 0 float3 position, 1 float3 normal, 2 float2 uv, 3 float4 tangent, 4 uint material.
    QVector<float> rasterVertexData() const;

    // 3 x float4 per material, matching this HLSL struct:
    //   struct MeshMaterial { float4 baseColor; float4 emissiveMetallic; float4 roughness; };
    //   (emissiveMetallic.xyz = emissive, .w = metallic; roughness.x = roughness, yzw reserved)
    QVector<float> gpuMaterialData() const;
};

bool isSupportedMeshFile(const QString &path);
QString meshFileDialogFilter();

bool loadMeshFile(const QString &path, MeshData *out, const MeshLoadOptions &options = {},
                  QString *errorOut = nullptr);

// loadMeshFile with a small cache keyed on path, size, modification time and options: recompiling a shader
// does not re-parse an unchanged mesh, and re-exporting the file picks up the new version. Thread-safe; the
// parse runs outside the cache lock so a background load does not block lookups.
bool loadMeshFileCached(const QString &path, MeshData *out, const MeshLoadOptions &options = {},
                        QString *errorOut = nullptr);

enum class MeshCacheState { Missing, Ready, Failed };
// Non-blocking: reports whether loadMeshFileCached would return immediately, and fills out/errorOut if so.
MeshCacheState meshCacheLookup(const QString &path, const MeshLoadOptions &options, MeshData *out = nullptr,
                               QString *errorOut = nullptr);

// Files a mesh needs next to it (OBJ: its .mtl; glTF: external buffers and images), as paths relative to the
// mesh's folder. Used to pack complete bundles. Paths that leave the folder are left out.
QStringList meshFileDependencies(const QString &path);

#endif
