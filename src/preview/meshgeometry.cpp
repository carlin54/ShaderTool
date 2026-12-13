#include "meshgeometry.h"

#include <QFile>
#include <QTextStream>
#include <QVector3D>
#include <QVector2D>

#include <QRegularExpression>

#include <algorithm>
#include <cstring>

bool loadObjFile(const QString &path, QVector<float> *outInterleavedVertices, QVector<uint32_t> *outIndices,
                 bool fitToUnitSphere)
{
    if (!outInterleavedVertices || !outIndices)
        return false;
    *outInterleavedVertices = {};
    *outIndices = {};

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text))
        return false;

    QVector<QVector3D> positions;
    QVector<QVector3D> normals;
    QVector<QVector2D> texcoords;

    // Per emitted vertex: which OBJ position it came from, and whether the file supplied a normal.
    QVector<int> cornerPos;
    QVector<bool> cornerHasNormal;
    bool anyMissingNormal = false;

    static const QRegularExpression ws(QStringLiteral("\\s+"));

    QTextStream ts(&f);
    while (!ts.atEnd()) {
        const QString line = ts.readLine().trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#')))
            continue;
        const QStringList p = line.split(ws, Qt::SkipEmptyParts);
        if (p.isEmpty())
            continue;
        if (p[0] == QStringLiteral("v") && p.size() >= 4) {
            positions.append(QVector3D(p[1].toFloat(), p[2].toFloat(), p[3].toFloat()));
        } else if (p[0] == QStringLiteral("vn") && p.size() >= 4) {
            normals.append(QVector3D(p[1].toFloat(), p[2].toFloat(), p[3].toFloat()));
        } else if (p[0] == QStringLiteral("vt") && p.size() >= 3) {
            texcoords.append(QVector2D(p[1].toFloat(), p[2].toFloat()));
        } else if (p[0] == QStringLiteral("f") && p.size() >= 4) {
            const int n = p.size() - 1;
            auto parseFaceVert = [&](const QString &s) {
                const QStringList parts = s.split(QLatin1Char('/'));
                int vi = parts.isEmpty() ? 0 : parts[0].toInt();
                int ti = parts.size() > 1 && !parts[1].isEmpty() ? parts[1].toInt() : 0;
                int ni = parts.size() > 2 && !parts[2].isEmpty() ? parts[2].toInt() : 0;
                if (vi < 0)
                    vi = positions.size() + vi + 1;
                if (ti < 0)
                    ti = texcoords.size() + ti + 1;
                if (ni < 0)
                    ni = normals.size() + ni + 1;
                const bool posOk = vi > 0 && vi <= positions.size();
                const bool nrmOk = ni > 0 && ni <= normals.size();
                QVector3D pos = posOk ? positions[vi - 1] : QVector3D();
                QVector3D nrm = nrmOk ? normals[ni - 1] : QVector3D(0, 1, 0);
                QVector2D uv = (ti > 0 && ti <= texcoords.size()) ? texcoords[ti - 1] : QVector2D();
                uint32_t idx = uint32_t(outInterleavedVertices->size() / 8);
                outInterleavedVertices->append(pos.x());
                outInterleavedVertices->append(pos.y());
                outInterleavedVertices->append(pos.z());
                outInterleavedVertices->append(nrm.x());
                outInterleavedVertices->append(nrm.y());
                outInterleavedVertices->append(nrm.z());
                outInterleavedVertices->append(uv.x());
                outInterleavedVertices->append(uv.y());
                cornerPos.append(posOk ? vi - 1 : -1);
                cornerHasNormal.append(nrmOk);
                if (!nrmOk)
                    anyMissingNormal = true;
                return idx;
            };

            QVector<uint32_t> ids;
            ids.reserve(n);
            for (int i = 1; i <= n; ++i)
                ids.append(parseFaceVert(p[i]));
            for (int t = 1; t + 1 < ids.size(); ++t) {
                outIndices->append(ids[0]);
                outIndices->append(ids[t]);
                outIndices->append(ids[t + 1]);
            }
        }
    }

    if (outIndices->isEmpty())
        return false;

    float *v = outInterleavedVertices->data();
    const int vertCount = outInterleavedVertices->size() / 8;

    // Generate smooth normals for vertices the file gave none (e.g. the Stanford bunny / Utah teapot OBJs).
    // Without this every such vertex used (0,1,0) and lit shaders rendered the mesh as a flat silhouette.
    if (anyMissingNormal) {
        QVector<QVector3D> accum(positions.size(), QVector3D());
        for (int t = 0; t + 2 < outIndices->size(); t += 3) {
            const uint32_t a = (*outIndices)[t], b = (*outIndices)[t + 1], c = (*outIndices)[t + 2];
            const QVector3D pa(v[a * 8], v[a * 8 + 1], v[a * 8 + 2]);
            const QVector3D pb(v[b * 8], v[b * 8 + 1], v[b * 8 + 2]);
            const QVector3D pc(v[c * 8], v[c * 8 + 1], v[c * 8 + 2]);
            const QVector3D fn = QVector3D::crossProduct(pb - pa, pc - pa); // length = 2 * area
            for (uint32_t k : {a, b, c}) {
                const int pi = cornerPos[int(k)];
                if (pi >= 0)
                    accum[pi] += fn;
            }
        }
        for (int i = 0; i < vertCount; ++i) {
            if (cornerHasNormal[i])
                continue;
            const int pi = cornerPos[i];
            QVector3D nrm = pi >= 0 ? accum[pi] : QVector3D();
            nrm = nrm.lengthSquared() > 0.f ? nrm.normalized() : QVector3D(0, 1, 0);
            v[i * 8 + 3] = nrm.x();
            v[i * 8 + 4] = nrm.y();
            v[i * 8 + 5] = nrm.z();
        }
    }

    if (fitToUnitSphere && vertCount > 0) {
        QVector3D mn(v[0], v[1], v[2]);
        QVector3D mx = mn;
        for (int i = 0; i < vertCount; ++i) {
            const QVector3D p(v[i * 8], v[i * 8 + 1], v[i * 8 + 2]);
            mn = QVector3D(std::min(mn.x(), p.x()), std::min(mn.y(), p.y()), std::min(mn.z(), p.z()));
            mx = QVector3D(std::max(mx.x(), p.x()), std::max(mx.y(), p.y()), std::max(mx.z(), p.z()));
        }
        const QVector3D centre = (mn + mx) * 0.5f;
        float radius = 0.f;
        for (int i = 0; i < vertCount; ++i)
            radius = std::max(radius, (QVector3D(v[i * 8], v[i * 8 + 1], v[i * 8 + 2]) - centre).length());
        const float scale = radius > 0.f ? 1.f / radius : 1.f;
        for (int i = 0; i < vertCount; ++i) {
            v[i * 8 + 0] = (v[i * 8 + 0] - centre.x()) * scale;
            v[i * 8 + 1] = (v[i * 8 + 1] - centre.y()) * scale;
            v[i * 8 + 2] = (v[i * 8 + 2] - centre.z()) * scale;
        }
    }

    return true;
}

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
