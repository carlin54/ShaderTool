#include "meshgeometry.h"

#include <cstring>

static VkResult createBuffer(QVulkanWindow *window, QVulkanDeviceFunctions *df, VkDeviceSize size,
                             VkBufferUsageFlags usage, VkMemoryPropertyFlags, VkBuffer *outBuf,
                             VkDeviceMemory *outMem, void **mappedOut)
{
    VkDevice dev = window->device();
    VkBufferCreateInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bi.size = size;
    bi.usage = usage;
    VkResult err = df->vkCreateBuffer(dev, &bi, nullptr, outBuf);
    if (err != VK_SUCCESS)
        return err;

    VkMemoryRequirements req{};
    df->vkGetBufferMemoryRequirements(dev, *outBuf, &req);

    const uint32_t memIndex = window->hostVisibleMemoryIndex();
    if (!(req.memoryTypeBits & (1u << memIndex))) {
        df->vkDestroyBuffer(dev, *outBuf, nullptr);
        *outBuf = VK_NULL_HANDLE;
        return VK_ERROR_INITIALIZATION_FAILED;
    }

    VkMemoryAllocateInfo alloc{};
    alloc.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    alloc.allocationSize = req.size;
    alloc.memoryTypeIndex = memIndex;
    err = df->vkAllocateMemory(dev, &alloc, nullptr, outMem);
    if (err != VK_SUCCESS) {
        df->vkDestroyBuffer(dev, *outBuf, nullptr);
        *outBuf = VK_NULL_HANDLE;
        return err;
    }
    err = df->vkBindBufferMemory(dev, *outBuf, *outMem, 0);
    if (err != VK_SUCCESS) {
        df->vkFreeMemory(dev, *outMem, nullptr);
        df->vkDestroyBuffer(dev, *outBuf, nullptr);
        *outBuf = VK_NULL_HANDLE;
        *outMem = VK_NULL_HANDLE;
        return err;
    }
    if (mappedOut) {
        err = df->vkMapMemory(dev, *outMem, 0, size, 0, mappedOut);
        if (err != VK_SUCCESS) {
            df->vkFreeMemory(dev, *outMem, nullptr);
            df->vkDestroyBuffer(dev, *outBuf, nullptr);
            *outBuf = VK_NULL_HANDLE;
            *outMem = VK_NULL_HANDLE;
            *mappedOut = nullptr;
            return err;
        }
    }
    return VK_SUCCESS;
}

VkResult createMeshGeometry(QVulkanWindow *window, QVulkanDeviceFunctions *df,
                            const QVector<float> &interleavedVertices, const QVector<uint32_t> &indices,
                            MeshGeometry *out)
{
    if (!window || !df || !out || interleavedVertices.isEmpty() || indices.isEmpty())
        return VK_ERROR_INITIALIZATION_FAILED;

    const VkDeviceSize vbSize = VkDeviceSize(interleavedVertices.size() * sizeof(float));
    const VkDeviceSize ibSize = VkDeviceSize(indices.size() * sizeof(uint32_t));

    void *vm = nullptr;
    VkResult err = createBuffer(window, df, vbSize,
                                VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                                VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                                &out->vertexBuffer, &out->vertexMemory, &vm);
    if (err != VK_SUCCESS)
        return err;
    std::memcpy(vm, interleavedVertices.constData(), size_t(vbSize));
    df->vkUnmapMemory(window->device(), out->vertexMemory);

    void *im = nullptr;
    err = createBuffer(window, df, ibSize,
                       VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       &out->indexBuffer, &out->indexMemory, &im);
    if (err != VK_SUCCESS) {
        destroyMeshGeometry(df, window->device(), out);
        return err;
    }
    std::memcpy(im, indices.constData(), size_t(ibSize));
    df->vkUnmapMemory(window->device(), out->indexMemory);

    out->indexCount = uint32_t(indices.size());
    return VK_SUCCESS;
}

void destroyMeshGeometry(QVulkanDeviceFunctions *df, VkDevice dev, MeshGeometry *mesh)
{
    if (!df || !mesh || dev == VK_NULL_HANDLE)
        return;
    if (mesh->vertexBuffer) {
        df->vkDestroyBuffer(dev, mesh->vertexBuffer, nullptr);
        mesh->vertexBuffer = VK_NULL_HANDLE;
    }
    if (mesh->vertexMemory) {
        df->vkFreeMemory(dev, mesh->vertexMemory, nullptr);
        mesh->vertexMemory = VK_NULL_HANDLE;
    }
    if (mesh->indexBuffer) {
        df->vkDestroyBuffer(dev, mesh->indexBuffer, nullptr);
        mesh->indexBuffer = VK_NULL_HANDLE;
    }
    if (mesh->indexMemory) {
        df->vkFreeMemory(dev, mesh->indexMemory, nullptr);
        mesh->indexMemory = VK_NULL_HANDLE;
    }
    mesh->indexCount = 0;
}
