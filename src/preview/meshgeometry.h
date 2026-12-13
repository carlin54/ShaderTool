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

// Minimal OBJ (v/vn/vt/f, polygons are fan-triangulated). Returns false on failure.
// Faces without `vn` normals get smooth, area-weighted vertex normals generated from the positions.
// When fitToUnitSphere is true the mesh is recentred on its bounding-box centre and uniformly scaled so it
// fits inside a sphere of radius 1, matching the camera setup used by the bundled mesh examples.
bool loadObjFile(const QString &path, QVector<float> *outInterleavedVertices, QVector<uint32_t> *outIndices,
                 bool fitToUnitSphere = true);

VkResult createMeshGeometry(QVulkanWindow *window, QVulkanDeviceFunctions *df,
                            const QVector<float> &interleavedVertices, const QVector<uint32_t> &indices,
                            MeshGeometry *out);

void destroyMeshGeometry(QVulkanDeviceFunctions *df, VkDevice dev, MeshGeometry *mesh);

#endif
