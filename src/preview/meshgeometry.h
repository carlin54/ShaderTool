#ifndef MESHGEOMETRY_H
#define MESHGEOMETRY_H

#include <QString>
#include <QVector>
#include <QVulkanDeviceFunctions>
#include <QVulkanWindow>

#include <vulkan/vulkan.h>

// GPU vertex/index buffers for the raster preview. Vertex layout: MeshData::rasterVertexData() (meshloader.h).
struct MeshGeometry {
    VkBuffer vertexBuffer = VK_NULL_HANDLE;
    VkBuffer indexBuffer = VK_NULL_HANDLE;
    VkDeviceMemory vertexMemory = VK_NULL_HANDLE;
    VkDeviceMemory indexMemory = VK_NULL_HANDLE;
    uint32_t indexCount = 0;
};

VkResult createMeshGeometry(QVulkanWindow *window, QVulkanDeviceFunctions *df,
                            const QVector<float> &interleavedVertices, const QVector<uint32_t> &indices,
                            MeshGeometry *out);

void destroyMeshGeometry(QVulkanDeviceFunctions *df, VkDevice dev, MeshGeometry *mesh);

#endif
