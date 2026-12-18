#include "meshgeometry.h"

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMutex>
#include <QVector2D>
#include <QVector3D>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_map>

namespace {

struct CornerKey {
    int v, t, n;
    bool operator==(const CornerKey &o) const { return v == o.v && t == o.t && n == o.n; }
};
struct CornerKeyHash {
    size_t operator()(const CornerKey &k) const
    {
        size_t h = size_t(uint32_t(k.v));
        h = h * 0x9E3779B97F4A7C15ull ^ size_t(uint32_t(k.t));
        h = h * 0x9E3779B97F4A7C15ull ^ size_t(uint32_t(k.n));
        return h;
    }
};

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

// Splits one line into whitespace-separated tokens without allocating per token.
int tokenize(QByteArrayView line, QByteArrayView *out, int maxTokens)
{
    int n = 0;
    qsizetype i = 0;
    const qsizetype len = line.size();
    while (i < len && n < maxTokens) {
        while (i < len && isSpace(line[i]))
            ++i;
        if (i >= len || line[i] == '#')
            break;
        const qsizetype s = i;
        while (i < len && !isSpace(line[i]))
            ++i;
        out[n++] = line.sliced(s, i - s);
    }
    return n;
}

} // namespace

bool loadObjFile(const QString &path, QVector<float> *outInterleavedVertices, QVector<uint32_t> *outIndices,
                 bool fitToUnitSphere, QString *errorOut)
{
    auto fail = [&](const QString &msg) {
        if (errorOut)
            *errorOut = msg;
        if (outInterleavedVertices)
            *outInterleavedVertices = {};
        if (outIndices)
            *outIndices = {};
        return false;
    };
    if (!outInterleavedVertices || !outIndices)
        return fail(QStringLiteral("internal error: no output buffers"));
    *outInterleavedVertices = {};
    *outIndices = {};

    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("cannot open %1: %2").arg(QFileInfo(path).fileName(), f.errorString()));
    const QByteArray data = f.readAll();
    const QString fileName = QFileInfo(path).fileName();

    QVector<QVector3D> positions;
    QVector<QVector3D> normals;
    QVector<QVector2D> texcoords;
    QVector<float> &v = *outInterleavedVertices;
    QVector<uint32_t> &indices = *outIndices;

    // Per emitted vertex: which OBJ position it came from, and whether the file supplied a normal.
    QVector<int> cornerPos;
    QVector<bool> cornerHasNormal;
    bool anyMissingNormal = false;
    std::unordered_map<CornerKey, uint32_t, CornerKeyHash> cornerIndex;

    constexpr int kMaxTokens = 256;
    QByteArrayView tok[kMaxTokens];
    QVector<uint32_t> face;

    auto parseFloats = [&](int count, float *dst) -> bool {
        for (int i = 0; i < count; ++i) {
            bool ok = false;
            dst[i] = tok[1 + i].toFloat(&ok);
            if (!ok || !std::isfinite(dst[i]))
                return false;
        }
        return true;
    };

    const QByteArrayView all(data);
    qsizetype pos = 0;
    int lineNo = 0;
    while (pos < all.size()) {
        qsizetype eol = all.indexOf('\n', pos);
        if (eol < 0)
            eol = all.size();
        const QByteArrayView line = all.sliced(pos, eol - pos);
        pos = eol + 1;
        ++lineNo;

        const int nt = tokenize(line, tok, kMaxTokens);
        if (nt == 0)
            continue;
        const QByteArrayView kw = tok[0];
        auto lineError = [&](const QString &what) {
            return fail(QStringLiteral("%1 line %2: %3").arg(fileName).arg(lineNo).arg(what));
        };

        if (kw == "v") {
            float xyz[3];
            if (nt < 4 || !parseFloats(3, xyz))
                return lineError(QStringLiteral("bad vertex position"));
            positions.append(QVector3D(xyz[0], xyz[1], xyz[2]));
        } else if (kw == "vn") {
            float xyz[3];
            if (nt < 4 || !parseFloats(3, xyz))
                return lineError(QStringLiteral("bad vertex normal"));
            normals.append(QVector3D(xyz[0], xyz[1], xyz[2]));
        } else if (kw == "vt") {
            float uv[2] = {0.f, 0.f};
            if (nt < 2 || !parseFloats(nt >= 3 ? 2 : 1, uv))
                return lineError(QStringLiteral("bad texture coordinate"));
            texcoords.append(QVector2D(uv[0], uv[1]));
        } else if (kw == "f") {
            if (nt < 4)
                return lineError(QStringLiteral("face needs at least 3 vertices"));
            if (nt == kMaxTokens)
                return lineError(QStringLiteral("face has too many vertices"));
            face.clear();
            for (int i = 1; i < nt; ++i) {
                // v, v/vt, v//vn or v/vt/vn; negative indices are relative to the end of the list so far.
                int idx[3] = {0, 0, 0};
                const QByteArrayView s = tok[i];
                qsizetype start = 0;
                for (int part = 0; part < 3 && start <= s.size(); ++part) {
                    qsizetype slash = s.indexOf('/', start);
                    if (slash < 0)
                        slash = s.size();
                    const QByteArrayView field = s.sliced(start, slash - start);
                    if (!field.isEmpty()) {
                        bool ok = false;
                        idx[part] = field.toInt(&ok);
                        if (!ok)
                            return lineError(QStringLiteral("bad face index \"%1\"").arg(QString::fromLatin1(s)));
                    }
                    start = slash + 1;
                }
                const int counts[3] = {int(positions.size()), int(texcoords.size()), int(normals.size())};
                for (int k = 0; k < 3; ++k) {
                    if (idx[k] < 0)
                        idx[k] = counts[k] + idx[k] + 1;
                    else if (idx[k] == 0 && k == 0)
                        idx[k] = -1;
                    if ((k == 0 || idx[k] != 0) && (idx[k] < 1 || idx[k] > counts[k])) {
                        static const char *names[3] = {"vertex", "texture coordinate", "normal"};
                        return lineError(QStringLiteral("face refers to %1 \"%2\", which does not exist")
                                             .arg(QLatin1String(names[k]), QString::fromLatin1(s)));
                    }
                }
                const CornerKey key{idx[0], idx[1], idx[2]};
                auto it = cornerIndex.find(key);
                if (it == cornerIndex.end()) {
                    const uint32_t out = uint32_t(cornerPos.size());
                    const QVector3D p = positions[idx[0] - 1];
                    const bool hasN = idx[2] != 0;
                    const QVector3D nrm = hasN ? normals[idx[2] - 1] : QVector3D(0, 1, 0);
                    const QVector2D uv = idx[1] != 0 ? QVector2D(texcoords[idx[1] - 1].x(), 1.f - texcoords[idx[1] - 1].y())
                                                       : QVector2D();
                    const float vtx[8] = {p.x(), p.y(), p.z(), nrm.x(), nrm.y(), nrm.z(), uv.x(), uv.y()};
                    for (float x : vtx)
                        v.append(x);
                    cornerPos.append(idx[0] - 1);
                    cornerHasNormal.append(hasN);
                    anyMissingNormal = anyMissingNormal || !hasN;
                    it = cornerIndex.emplace(key, out).first;
                }
                face.append(it->second);
            }
            for (int t = 1; t + 1 < face.size(); ++t) {
                indices.append(face[0]);
                indices.append(face[t]);
                indices.append(face[t + 1]);
            }
        }
    }

    if (indices.isEmpty())
        return fail(QStringLiteral("%1 has no faces (only triangle/polygon \"f\" records are drawn)").arg(fileName));

    float *vp = v.data();
    const int vertCount = int(v.size() / 8);

    // Generate smooth normals for vertices the file gave none (e.g. the Stanford bunny / Utah teapot OBJs).
    // Without this every such vertex used (0,1,0) and lit shaders rendered the mesh as a flat silhouette.
    if (anyMissingNormal) {
        QVector<QVector3D> accum(positions.size(), QVector3D());
        for (qsizetype t = 0; t + 2 < indices.size(); t += 3) {
            const uint32_t a = indices[t], b = indices[t + 1], c = indices[t + 2];
            const QVector3D pa(vp[a * 8], vp[a * 8 + 1], vp[a * 8 + 2]);
            const QVector3D pb(vp[b * 8], vp[b * 8 + 1], vp[b * 8 + 2]);
            const QVector3D pc(vp[c * 8], vp[c * 8 + 1], vp[c * 8 + 2]);
            const QVector3D fn = QVector3D::crossProduct(pb - pa, pc - pa); // length = 2 * area
            for (uint32_t k : {a, b, c})
                accum[cornerPos[int(k)]] += fn;
        }
        for (int i = 0; i < vertCount; ++i) {
            if (cornerHasNormal[i])
                continue;
            QVector3D nrm = accum[cornerPos[i]];
            nrm = nrm.lengthSquared() > 0.f ? nrm.normalized() : QVector3D(0, 1, 0);
            vp[i * 8 + 3] = nrm.x();
            vp[i * 8 + 4] = nrm.y();
            vp[i * 8 + 5] = nrm.z();
        }
    }

    if (fitToUnitSphere && vertCount > 0) {
        QVector3D mn(vp[0], vp[1], vp[2]);
        QVector3D mx = mn;
        for (int i = 0; i < vertCount; ++i) {
            const QVector3D p(vp[i * 8], vp[i * 8 + 1], vp[i * 8 + 2]);
            mn = QVector3D(std::min(mn.x(), p.x()), std::min(mn.y(), p.y()), std::min(mn.z(), p.z()));
            mx = QVector3D(std::max(mx.x(), p.x()), std::max(mx.y(), p.y()), std::max(mx.z(), p.z()));
        }
        const QVector3D centre = (mn + mx) * 0.5f;
        float radius = 0.f;
        for (int i = 0; i < vertCount; ++i)
            radius = std::max(radius, (QVector3D(vp[i * 8], vp[i * 8 + 1], vp[i * 8 + 2]) - centre).length());
        const float scale = radius > 0.f ? 1.f / radius : 1.f;
        for (int i = 0; i < vertCount; ++i) {
            vp[i * 8 + 0] = (vp[i * 8 + 0] - centre.x()) * scale;
            vp[i * 8 + 1] = (vp[i * 8 + 1] - centre.y()) * scale;
            vp[i * 8 + 2] = (vp[i * 8 + 2] - centre.z()) * scale;
        }
    }

    if (errorOut)
        errorOut->clear();
    return true;
}

bool loadObjFileCached(const QString &path, QVector<float> *outInterleavedVertices, QVector<uint32_t> *outIndices,
                       QString *errorOut)
{
    struct Entry {
        qint64 size = -1;
        QDateTime mtime;
        bool ok = false;
        QString error;
        QVector<float> vertices;
        QVector<uint32_t> indices;
    };
    static QMutex mutex;
    static QHash<QString, Entry> cache;

    const QFileInfo fi(path);
    if (!fi.exists()) {
        if (errorOut)
            *errorOut = QStringLiteral("mesh file not found: %1").arg(path);
        if (outInterleavedVertices)
            *outInterleavedVertices = {};
        if (outIndices)
            *outIndices = {};
        return false;
    }
    const QString key = fi.absoluteFilePath();
    const qint64 size = fi.size();
    const QDateTime mtime = fi.lastModified();

    QMutexLocker lock(&mutex);
    auto it = cache.find(key);
    if (it == cache.end() || it->size != size || it->mtime != mtime) {
        if (cache.size() >= 4 && it == cache.end())
            cache.clear(); // tiny cache: the raster and RT previews normally share one mesh
        Entry e;
        e.size = size;
        e.mtime = mtime;
        e.ok = loadObjFile(key, &e.vertices, &e.indices, true, &e.error);
        it = cache.insert(key, e);
    }
    if (outInterleavedVertices)
        *outInterleavedVertices = it->vertices; // implicitly shared, no copy
    if (outIndices)
        *outIndices = it->indices;
    if (errorOut)
        *errorOut = it->error;
    return it->ok;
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
