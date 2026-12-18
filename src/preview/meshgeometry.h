#ifndef MESHGEOMETRY_H
#define MESHGEOMETRY_H

#include <QString>
#include <QVector>
#include <QVulkanDeviceFunctions>
#include <QVulkanWindow>

#include <vulkan/vulkan.h>

// Interleaved vertex: float3 pos, float3 normal, float2 uv (32 bytes).
struct MeshGeometry {
    VkBuffer vertexBuffer = VK_NULL_HANDLE;
    VkBuffer indexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
    VkDeviceMemory indexMemory = VK_NULL_HANDLE;
    uint32_t indexCount = 0;
};

// Minimal OBJ (v/vn/vt/f, polygons are fan-triangulated; o/g/s/usemtl/mtllib/l/p are ignored).
// Returns false on failure and, when errorOut is set, a message naming the offending line.
// Corners that share the same v/vt/vn triple share one output vertex.
// Faces without `vn` normals get smooth, area-weighted vertex normals generated from the positions.
// Texture V is flipped (v' = 1 - v): OBJ puts V=0 at the bottom of the image, Vulkan samples row 0 at the top.
// When fitToUnitSphere is true the mesh is recentred on its bounding-box centre and uniformly scaled so it
// fits inside a sphere of radius 1, matching the camera setup used by the bundled mesh examples.
bool loadObjFile(const QString &path, QVector<float> *outInterleavedVertices, QVector<uint32_t> *outIndices,
                 bool fitToUnitSphere = true, QString *errorOut = nullptr);

// loadObjFile (fit to unit sphere) with a small cache keyed on path, size and modification time, so
// recompiling a shader does not re-parse an unchanged mesh but re-exporting the OBJ picks up the new file.
bool loadObjFileCached(const QString &path, QVector<float> *outInterleavedVertices, QVector<uint32_t> *outIndices,
                       QString *errorOut = nullptr);

VkResult createMeshGeometry(QVulkanWindow *window, QVulkanDeviceFunctions *df,
                            const QVector<float> &interleavedVertices, const QVector<uint32_t> &indices,
                            MeshGeometry *out);

void destroyMeshGeometry(QVulkanDeviceFunctions *df, VkDevice dev, MeshGeometry *mesh);

#endif
