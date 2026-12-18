#include "meshloader.h"

#include <QByteArrayView>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QMatrix4x4>
#include <QMutex>
#include <QSet>
#include <QVector2D>
#include <QVector3D>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <unordered_map>

#include <cgltf.h>

// ---------------------------------------------------------------------------------------------------------
// Shared helpers
// ---------------------------------------------------------------------------------------------------------

namespace {

MeshMaterial makeMaterial(const QString &name = QString())
{
    MeshMaterial m;
    m.name = name;
    return m;
}

QString cleanAbs(const QString &p) { return QDir::cleanPath(QFileInfo(p).absoluteFilePath()); }

// Resolves `rel` against `baseDir` and returns the absolute path, or an empty string when `rel` is absolute or
// leaves baseDir. Mesh files come from the internet; they must not make ShaderTool read arbitrary files.
QString resolveInside(const QString &baseDir, const QString &rel)
{
    if (rel.isEmpty() || QDir::isAbsolutePath(rel) || rel.contains(QLatin1Char(':')))
        return QString();
    const QString base = QDir::cleanPath(baseDir);
    const QString abs = QDir::cleanPath(base + QLatin1Char('/') + rel);
    if (!abs.startsWith(base + QLatin1Char('/')))
        return QString();
    return abs;
}

bool isUnder(const QString &baseDir, const QString &absPath)
{
    const QString base = QDir::cleanPath(baseDir);
    return QDir::cleanPath(absPath).startsWith(base + QLatin1Char('/'));
}

QVector3D anyPerpendicular(const QVector3D &n)
{
    const QVector3D axis = std::fabs(n.x()) < 0.9f ? QVector3D(1, 0, 0) : QVector3D(0, 1, 0);
    return QVector3D::crossProduct(n, axis).normalized();
}

QVector3D vpos(const MeshData &m, uint32_t i)
{
    const float *v = m.vertices.constData() + qsizetype(i) * MeshData::kFloatsPerVertex;
    return QVector3D(v[0], v[1], v[2]);
}

// Fills tangents for vertices whose hasTangent flag is false (Lengyel's per-triangle UV derivative method,
// accumulated per vertex, Gram-Schmidt against the normal; w carries the bitangent handedness).
void generateTangents(MeshData &m, const QVector<bool> &hasTangent)
{
    const int n = m.vertexCount();
    m.tangents.resize(qsizetype(n) * MeshData::kFloatsPerTangent);
    if (std::all_of(hasTangent.cbegin(), hasTangent.cend(), [](bool b) { return b; }))
        return;
    QVector<QVector3D> tan(n), bit(n);
    const float *v = m.vertices.constData();
    for (qsizetype t = 0; t + 2 < m.indices.size(); t += 3) {
        const uint32_t i0 = m.indices[t], i1 = m.indices[t + 1], i2 = m.indices[t + 2];
        const float *a = v + qsizetype(i0) * 8, *b = v + qsizetype(i1) * 8, *c = v + qsizetype(i2) * 8;
        const QVector3D e1(b[0] - a[0], b[1] - a[1], b[2] - a[2]);
        const QVector3D e2(c[0] - a[0], c[1] - a[1], c[2] - a[2]);
        const float du1 = b[6] - a[6], dv1 = b[7] - a[7], du2 = c[6] - a[6], dv2 = c[7] - a[7];
        const float r = du1 * dv2 - du2 * dv1;
        if (std::fabs(r) < 1e-20f)
            continue;
        const float f = 1.f / r;
        const QVector3D tt = (e1 * dv2 - e2 * dv1) * f;
        const QVector3D bb = (e2 * du1 - e1 * du2) * f;
        for (uint32_t k : {i0, i1, i2}) {
            tan[int(k)] += tt;
            bit[int(k)] += bb;
        }
    }
    float *out = m.tangents.data();
    for (int i = 0; i < n; ++i) {
        if (hasTangent[i])
            continue;
        const QVector3D nrm(v[i * 8 + 3], v[i * 8 + 4], v[i * 8 + 5]);
        QVector3D t = tan[i] - nrm * QVector3D::dotProduct(nrm, tan[i]);
        float w = 1.f;
        if (t.lengthSquared() < 1e-12f || !std::isfinite(t.x() + t.y() + t.z())) {
            t = anyPerpendicular(nrm);
        } else {
            t.normalize();
            w = QVector3D::dotProduct(QVector3D::crossProduct(nrm, t), bit[i]) < 0.f ? -1.f : 1.f;
        }
        out[i * 4 + 0] = t.x();
        out[i * 4 + 1] = t.y();
        out[i * 4 + 2] = t.z();
        out[i * 4 + 3] = w;
    }
}

void fitToUnitSphere(MeshData &m)
{
    const int n = m.vertexCount();
    if (n == 0)
        return;
    float *v = m.vertices.data();
    QVector3D mn(v[0], v[1], v[2]);
    QVector3D mx = mn;
    for (int i = 0; i < n; ++i) {
        const QVector3D p(v[i * 8], v[i * 8 + 1], v[i * 8 + 2]);
        mn = QVector3D(std::min(mn.x(), p.x()), std::min(mn.y(), p.y()), std::min(mn.z(), p.z()));
        mx = QVector3D(std::max(mx.x(), p.x()), std::max(mx.y(), p.y()), std::max(mx.z(), p.z()));
    }
    const QVector3D centre = (mn + mx) * 0.5f;
    float radius = 0.f;
    for (int i = 0; i < n; ++i)
        radius = std::max(radius, (QVector3D(v[i * 8], v[i * 8 + 1], v[i * 8 + 2]) - centre).length());
    const float scale = radius > 0.f ? 1.f / radius : 1.f;
    for (int i = 0; i < n; ++i) {
        v[i * 8 + 0] = (v[i * 8 + 0] - centre.x()) * scale;
        v[i * 8 + 1] = (v[i * 8 + 1] - centre.y()) * scale;
        v[i * 8 + 2] = (v[i * 8 + 2] - centre.z()) * scale;
    }
}

// Common tail of every loader: tangents, per-triangle materials, optional fit.
void finalizeMesh(MeshData &m, const QVector<bool> &hasTangent, const MeshLoadOptions &options)
{
    if (m.materials.isEmpty())
        m.materials.append(makeMaterial(QStringLiteral("default")));
    generateTangents(m, hasTangent);
    m.triangleMaterials.resize(m.indices.size() / 3);
    for (const MeshPart &p : m.parts)
        std::fill(m.triangleMaterials.begin() + p.firstIndex / 3,
                  m.triangleMaterials.begin() + (p.firstIndex + p.indexCount) / 3, p.material);
    if (options.fitToUnitSphere)
        fitToUnitSphere(m);
}

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\f' || c == '\v'; }

// Splits one line into whitespace-separated tokens without allocating per token. Stops at '#'.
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

// Everything after the keyword, trimmed: OBJ/MTL file names may contain spaces.
QString restOfLine(QByteArrayView line, QByteArrayView keyword)
{
    const qsizetype at = line.indexOf(keyword);
    QByteArrayView rest = line.sliced(at + keyword.size());
    const qsizetype hash = rest.indexOf('#');
    if (hash >= 0)
        rest = rest.first(hash);
    return QString::fromUtf8(rest).trimmed();
}

template <typename Fn>
void forEachLine(const QByteArray &data, Fn fn)
{
    const QByteArrayView all(data);
    qsizetype pos = 0;
    int lineNo = 0;
    while (pos < all.size()) {
        qsizetype eol = all.indexOf('\n', pos);
        if (eol < 0)
            eol = all.size();
        const QByteArrayView line = all.sliced(pos, eol - pos);
        pos = eol + 1;
        if (!fn(line, ++lineNo))
            return;
    }
}

// Locale-independent number parsing (QByteArrayView::toFloat/toInt need Qt 6.3; CI builds with Qt 6.2).
bool parseFloat(QByteArrayView t, float *out)
{
    const char *b = t.data(), *e = t.data() + t.size();
    if (b != e && *b == '+')
        ++b;
    const auto r = std::from_chars(b, e, *out);
    return r.ec == std::errc() && r.ptr == e;
}

bool parseInt(QByteArrayView t, int *out)
{
    const char *b = t.data(), *e = t.data() + t.size();
    if (b != e && *b == '+')
        ++b;
    const auto r = std::from_chars(b, e, *out);
    return r.ec == std::errc() && r.ptr == e;
}

bool parseFloats(const QByteArrayView *tok, int count, float *dst)
{
    for (int i = 0; i < count; ++i) {
        if (!parseFloat(tok[i], &dst[i]) || !std::isfinite(dst[i]))
            return false;
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------
// OBJ + MTL
// ---------------------------------------------------------------------------------------------------------

struct CornerKey {
    int v, t, n;
    uint32_t mat;
    bool operator==(const CornerKey &o) const { return v == o.v && t == o.t && n == o.n && mat == o.mat; }
};
struct CornerKeyHash {
    size_t operator()(const CornerKey &k) const
    {
        size_t h = size_t(uint32_t(k.v));
        h = h * 0x9E3779B97F4A7C15ull ^ size_t(uint32_t(k.t));
        h = h * 0x9E3779B97F4A7C15ull ^ size_t(uint32_t(k.n));
        h = h * 0x9E3779B97F4A7C15ull ^ size_t(k.mat);
        return h;
    }
};

void parseMtl(const QString &mtlPath, QVector<MeshMaterial> *materials, QHash<QString, uint32_t> *byName,
              QStringList *warnings)
{
    QFile f(mtlPath);
    if (!f.open(QIODevice::ReadOnly)) {
        warnings->append(QStringLiteral("material library %1 not found; using default materials")
                             .arg(QFileInfo(mtlPath).fileName()));
        return;
    }
    const QByteArray data = f.readAll();
    MeshMaterial *cur = nullptr;
    bool haveRoughness = false;
    float ns = -1.f;
    auto closeMaterial = [&]() {
        // Blinn-Phong exponent -> roughness, unless the PBR extension (Pr) gave one.
        if (cur && !haveRoughness && ns >= 0.f)
            cur->roughness = std::clamp(std::sqrt(2.f / (ns + 2.f)), 0.f, 1.f);
        haveRoughness = false;
        ns = -1.f;
    };
    QByteArrayView tok[8];
    forEachLine(data, [&](QByteArrayView line, int) {
        const int nt = tokenize(line, tok, 8);
        if (nt == 0)
            return true;
        const QByteArrayView kw = tok[0];
        float val[3] = {0, 0, 0};
        if (kw == "newmtl") {
            closeMaterial();
            const QString name = restOfLine(line, "newmtl");
            if (byName->contains(name)) {
                cur = nullptr; // first definition wins
                return true;
            }
            byName->insert(name, uint32_t(materials->size()));
            materials->append(makeMaterial(name));
            cur = &(*materials)[materials->size() - 1];
        } else if (!cur) {
            return true;
        } else if (kw == "Kd" && nt >= 4 && parseFloats(tok + 1, 3, val)) {
            std::copy(val, val + 3, cur->baseColor);
        } else if (kw == "d" && nt >= 2 && parseFloats(tok + 1, 1, val)) {
            cur->baseColor[3] = std::clamp(val[0], 0.f, 1.f);
        } else if (kw == "Tr" && nt >= 2 && parseFloats(tok + 1, 1, val)) {
            cur->baseColor[3] = std::clamp(1.f - val[0], 0.f, 1.f);
        } else if (kw == "Ke" && nt >= 4 && parseFloats(tok + 1, 3, val)) {
            std::copy(val, val + 3, cur->emissive);
        } else if (kw == "Ns" && nt >= 2 && parseFloats(tok + 1, 1, val)) {
            ns = std::max(0.f, val[0]);
        } else if (kw == "Pr" && nt >= 2 && parseFloats(tok + 1, 1, val)) {
            cur->roughness = std::clamp(val[0], 0.f, 1.f);
            haveRoughness = true;
        } else if (kw == "Pm" && nt >= 2 && parseFloats(tok + 1, 1, val)) {
            cur->metallic = std::clamp(val[0], 0.f, 1.f);
        } else if (kw == "map_Kd") {
            // Options such as -s/-o may precede the file name; the name is the last token.
            cur->baseColorTexture = QString::fromUtf8(tok[nt - 1]);
        }
        return true;
    });
    closeMaterial();
}

bool loadObj(const QString &path, MeshData *out, const MeshLoadOptions &options, QString *errorOut)
{
    const QString fileName = QFileInfo(path).fileName();
    const QString dir = QFileInfo(path).absolutePath();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *errorOut = QStringLiteral("cannot open %1: %2").arg(fileName, f.errorString());
        return false;
    }
    const QByteArray data = f.readAll();

    MeshData &m = *out;
    QVector<QVector3D> positions, normals;
    QVector<QVector2D> texcoords;
    QVector<int> cornerPos;
    QVector<bool> cornerHasNormal;
    bool anyMissingNormal = false;
    std::unordered_map<CornerKey, uint32_t, CornerKeyHash> cornerIndex;
    QHash<QString, uint32_t> materialByName;
    QSet<QString> warnedMaterials;
    int defaultMaterial = -1;
    int currentMaterial = -1;
    QString currentObject;
    int currentPart = -1;
    QString error;

    constexpr int kMaxTokens = 256;
    QByteArrayView tok[kMaxTokens];
    QVector<uint32_t> face;

    auto materialForFace = [&]() -> uint32_t {
        if (currentMaterial >= 0)
            return uint32_t(currentMaterial);
        if (defaultMaterial < 0) {
            defaultMaterial = int(m.materials.size());
            m.materials.append(makeMaterial(QStringLiteral("default")));
        }
        return uint32_t(defaultMaterial);
    };

    forEachLine(data, [&](QByteArrayView line, int lineNo) {
        const int nt = tokenize(line, tok, kMaxTokens);
        if (nt == 0)
            return true;
        const QByteArrayView kw = tok[0];
        auto lineError = [&](const QString &what) {
            error = QStringLiteral("%1 line %2: %3").arg(fileName).arg(lineNo).arg(what);
            return false;
        };

        if (kw == "v") {
            float xyz[3];
            if (nt < 4 || !parseFloats(tok + 1, 3, xyz))
                return lineError(QStringLiteral("bad vertex position"));
            positions.append(QVector3D(xyz[0], xyz[1], xyz[2]));
        } else if (kw == "vn") {
            float xyz[3];
            if (nt < 4 || !parseFloats(tok + 1, 3, xyz))
                return lineError(QStringLiteral("bad vertex normal"));
            normals.append(QVector3D(xyz[0], xyz[1], xyz[2]));
        } else if (kw == "vt") {
            float uv[2] = {0.f, 0.f};
            if (nt < 2 || !parseFloats(tok + 1, nt >= 3 ? 2 : 1, uv))
                return lineError(QStringLiteral("bad texture coordinate"));
            texcoords.append(QVector2D(uv[0], uv[1]));
        } else if (kw == "o" || kw == "g") {
            currentObject = restOfLine(line, kw);
        } else if (kw == "mtllib") {
            // Several libraries may be listed on one line; names with spaces are not supported then.
            for (int i = 1; i < nt; ++i) {
                const QString rel = nt == 2 ? restOfLine(line, "mtllib") : QString::fromUtf8(tok[i]);
                const QString abs = resolveInside(dir, rel);
                if (abs.isEmpty())
                    m.warnings.append(QStringLiteral("ignored material library outside the mesh folder: %1").arg(rel));
                else
                    parseMtl(abs, &m.materials, &materialByName, &m.warnings);
                if (nt == 2)
                    break;
            }
        } else if (kw == "usemtl") {
            const QString name = restOfLine(line, "usemtl");
            auto it = materialByName.find(name);
            if (it == materialByName.end()) {
                if (!warnedMaterials.contains(name)) {
                    warnedMaterials.insert(name);
                    m.warnings.append(QStringLiteral("material \"%1\" is not defined; using defaults").arg(name));
                }
                it = materialByName.insert(name, uint32_t(m.materials.size()));
                m.materials.append(makeMaterial(name));
            }
            currentMaterial = int(*it);
        } else if (kw == "f") {
            if (nt < 4)
                return lineError(QStringLiteral("face needs at least 3 vertices"));
            if (nt == kMaxTokens)
                return lineError(QStringLiteral("face has too many vertices"));
            const uint32_t mat = materialForFace();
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
                        if (!parseInt(field, &idx[part]))
                            return lineError(QStringLiteral("bad face index \"%1\"").arg(QString::fromLatin1(s)));
                        if (idx[part] < 0) {
                            const int count = part == 0 ? int(positions.size())
                                : part == 1 ? int(texcoords.size()) : int(normals.size());
                            idx[part] = count + idx[part] + 1;
                            if (idx[part] < 1)
                                idx[part] = -1; // force the range error below
                        }
                    } else if (part == 0) {
                        idx[0] = -1;
                    }
                    start = slash + 1;
                }
                const int counts[3] = {int(positions.size()), int(texcoords.size()), int(normals.size())};
                for (int k = 0; k < 3; ++k) {
                    if ((k == 0 || idx[k] != 0) && (idx[k] < 1 || idx[k] > counts[k])) {
                        static const char *names[3] = {"vertex", "texture coordinate", "normal"};
                        return lineError(QStringLiteral("face refers to %1 \"%2\", which does not exist")
                                             .arg(QLatin1String(names[k]), QString::fromLatin1(s)));
                    }
                }
                const CornerKey key{idx[0], idx[1], idx[2], mat};
                auto it = cornerIndex.find(key);
                if (it == cornerIndex.end()) {
                    const uint32_t outIdx = uint32_t(cornerPos.size());
                    const QVector3D p = positions[idx[0] - 1];
                    const bool hasN = idx[2] != 0;
                    const QVector3D nrm = hasN ? normals[idx[2] - 1] : QVector3D(0, 1, 0);
                    const QVector2D uv = idx[1] != 0
                        ? QVector2D(texcoords[idx[1] - 1].x(), 1.f - texcoords[idx[1] - 1].y())
                        : QVector2D();
                    const float vtx[8] = {p.x(), p.y(), p.z(), nrm.x(), nrm.y(), nrm.z(), uv.x(), uv.y()};
                    for (float x : vtx)
                        m.vertices.append(x);
                    m.vertexMaterials.append(mat);
                    cornerPos.append(idx[0] - 1);
                    cornerHasNormal.append(hasN);
                    anyMissingNormal = anyMissingNormal || !hasN;
                    it = cornerIndex.emplace(key, outIdx).first;
                }
                face.append(it->second);
            }
            if (currentPart < 0 || m.parts[currentPart].material != mat
                || m.parts[currentPart].name != currentObject) {
                MeshPart part;
                part.name = currentObject;
                part.firstIndex = uint32_t(m.indices.size());
                part.material = mat;
                m.parts.append(part);
                currentPart = int(m.parts.size()) - 1;
            }
            for (int t = 1; t + 1 < face.size(); ++t) {
                m.indices.append(face[0]);
                m.indices.append(face[t]);
                m.indices.append(face[t + 1]);
            }
            m.parts[currentPart].indexCount = uint32_t(m.indices.size()) - m.parts[currentPart].firstIndex;
        }
        return true;
    });

    if (!error.isEmpty()) {
        *errorOut = error;
        return false;
    }
    if (m.indices.isEmpty()) {
        *errorOut = QStringLiteral("%1 has no faces (only polygon \"f\" records are drawn)").arg(fileName);
        return false;
    }

    // Smooth, area-weighted normals for vertices the file gave none (e.g. the Stanford bunny / Utah teapot).
    if (anyMissingNormal) {
        float *v = m.vertices.data();
        QVector<QVector3D> accum(positions.size(), QVector3D());
        for (qsizetype t = 0; t + 2 < m.indices.size(); t += 3) {
            const uint32_t a = m.indices[t], b = m.indices[t + 1], c = m.indices[t + 2];
            const QVector3D fn = QVector3D::crossProduct(vpos(m, b) - vpos(m, a), vpos(m, c) - vpos(m, a));
            for (uint32_t k : {a, b, c})
                accum[cornerPos[int(k)]] += fn;
        }
        for (int i = 0; i < m.vertexCount(); ++i) {
            if (cornerHasNormal[i])
                continue;
            QVector3D nrm = accum[cornerPos[i]];
            nrm = nrm.lengthSquared() > 0.f ? nrm.normalized() : QVector3D(0, 1, 0);
            v[i * 8 + 3] = nrm.x();
            v[i * 8 + 4] = nrm.y();
            v[i * 8 + 5] = nrm.z();
        }
    }

    finalizeMesh(m, QVector<bool>(m.vertexCount(), false), options);
    return true;
}

QStringList objDependencies(const QString &path)
{
    QStringList deps;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return deps;
    const QByteArray data = f.readAll();
    const QString dir = QFileInfo(path).absolutePath();
    QByteArrayView tok[64];
    forEachLine(data, [&](QByteArrayView line, int) {
        const int nt = tokenize(line, tok, 64);
        if (nt >= 2 && tok[0] == "mtllib") {
            QStringList names;
            if (nt == 2)
                names << restOfLine(line, "mtllib");
            else
                for (int i = 1; i < nt; ++i)
                    names << QString::fromUtf8(tok[i]);
            for (const QString &n : names)
                if (!resolveInside(dir, n).isEmpty() && !deps.contains(n))
                    deps << n;
        }
        return true;
    });
    return deps;
}

// ---------------------------------------------------------------------------------------------------------
// glTF 2.0
// ---------------------------------------------------------------------------------------------------------

struct GltfReadContext {
    QString baseDir;
    QString error;
};

cgltf_result gltfRead(const cgltf_memory_options *, const cgltf_file_options *fileOptions, const char *path,
                      cgltf_size *size, void **data)
{
    auto *ctx = static_cast<GltfReadContext *>(fileOptions->user_data);
    const QString abs = cleanAbs(QString::fromUtf8(path));
    if (!isUnder(ctx->baseDir, abs)) {
        ctx->error = QStringLiteral("refers to a file outside its folder: %1").arg(QString::fromUtf8(path));
        return cgltf_result_file_not_found;
    }
    QFile f(abs);
    if (!f.open(QIODevice::ReadOnly)) {
        ctx->error = QStringLiteral("missing file %1").arg(QDir(ctx->baseDir).relativeFilePath(abs));
        return cgltf_result_file_not_found;
    }
    const QByteArray bytes = f.readAll();
    void *mem = std::malloc(size_t(std::max<qsizetype>(bytes.size(), 1)));
    if (!mem)
        return cgltf_result_out_of_memory;
    std::memcpy(mem, bytes.constData(), size_t(bytes.size()));
    *size = cgltf_size(bytes.size());
    *data = mem;
    return cgltf_result_success;
}

void gltfRelease(const cgltf_memory_options *, const cgltf_file_options *, void *data) { std::free(data); }

QString cgltfResultText(cgltf_result r)
{
    switch (r) {
    case cgltf_result_data_too_short: return QStringLiteral("file is truncated");
    case cgltf_result_unknown_format: return QStringLiteral("not a glTF file");
    case cgltf_result_invalid_json: return QStringLiteral("invalid JSON");
    case cgltf_result_invalid_gltf: return QStringLiteral("invalid glTF");
    case cgltf_result_invalid_options: return QStringLiteral("invalid options");
    case cgltf_result_file_not_found: return QStringLiteral("file not found");
    case cgltf_result_io_error: return QStringLiteral("I/O error");
    case cgltf_result_out_of_memory: return QStringLiteral("out of memory");
    case cgltf_result_legacy_gltf: return QStringLiteral("glTF 1.0 is not supported (only glTF 2.0)");
    default: return QStringLiteral("error %1").arg(int(r));
    }
}

struct CgltfDataDeleter {
    void operator()(cgltf_data *d) const { cgltf_free(d); }
};
using CgltfPtr = std::unique_ptr<cgltf_data, CgltfDataDeleter>;

QString decodedUri(const char *uri)
{
    QByteArray b(uri);
    cgltf_decode_uri(b.data());
    return QString::fromUtf8(b.constData());
}

bool isDataUri(const char *uri) { return uri && std::strncmp(uri, "data:", 5) == 0; }

void collectSceneNodes(cgltf_node *node, QVector<cgltf_node *> *out)
{
    if (node->mesh)
        out->append(node);
    for (cgltf_size i = 0; i < node->children_count; ++i)
        collectSceneNodes(node->children[i], out);
}

QVector<uint32_t> primitiveTriangles(const cgltf_primitive &prim, cgltf_size vertexCount, QString *error)
{
    QVector<uint32_t> raw;
    if (prim.indices) {
        raw.resize(qsizetype(prim.indices->count));
        for (cgltf_size i = 0; i < prim.indices->count; ++i) {
            const cgltf_size idx = cgltf_accessor_read_index(prim.indices, i);
            if (idx >= vertexCount) {
                *error = QStringLiteral("index %1 is out of range (%2 vertices)").arg(idx).arg(vertexCount);
                return {};
            }
            raw[qsizetype(i)] = uint32_t(idx);
        }
    } else {
        raw.resize(qsizetype(vertexCount));
        for (cgltf_size i = 0; i < vertexCount; ++i)
            raw[qsizetype(i)] = uint32_t(i);
    }
    QVector<uint32_t> tris;
    if (prim.type == cgltf_primitive_type_triangles) {
        tris = raw;
        tris.resize(raw.size() - raw.size() % 3);
    } else if (prim.type == cgltf_primitive_type_triangle_strip) {
        for (qsizetype i = 0; i + 2 < raw.size(); ++i) {
            if (i % 2 == 0)
                tris << raw[i] << raw[i + 1] << raw[i + 2];
            else
                tris << raw[i + 1] << raw[i] << raw[i + 2];
        }
    } else if (prim.type == cgltf_primitive_type_triangle_fan) {
        for (qsizetype i = 1; i + 1 < raw.size(); ++i)
            tris << raw[0] << raw[i] << raw[i + 1];
    }
    return tris;
}

bool loadGltf(const QString &path, MeshData *out, const MeshLoadOptions &options, QString *errorOut)
{
    const QString fileName = QFileInfo(path).fileName();
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) {
        *errorOut = QStringLiteral("cannot open %1: %2").arg(fileName, f.errorString());
        return false;
    }
    const QByteArray bytes = f.readAll(); // must outlive `data`: a .glb's BIN chunk points into it

    GltfReadContext ctx{QDir::cleanPath(QFileInfo(path).absolutePath()), QString()};
    cgltf_options opts{};
    opts.file.read = gltfRead;
    opts.file.release = gltfRelease;
    opts.file.user_data = &ctx;

    cgltf_data *raw = nullptr;
    cgltf_result r = cgltf_parse(&opts, bytes.constData(), cgltf_size(bytes.size()), &raw);
    CgltfPtr data(raw);
    if (r != cgltf_result_success) {
        *errorOut = QStringLiteral("%1: %2").arg(fileName, cgltfResultText(r));
        return false;
    }
    for (cgltf_size i = 0; i < data->extensions_required_count; ++i) {
        const QString ext = QString::fromUtf8(data->extensions_required[i]);
        if (ext == QLatin1String("KHR_draco_mesh_compression") || ext == QLatin1String("EXT_meshopt_compression")) {
            *errorOut = QStringLiteral("%1 uses %2, which ShaderTool does not decode. Re-export it without "
                                       "mesh compression (e.g. Blender: uncheck Compression).")
                            .arg(fileName, ext);
            return false;
        }
    }
    r = cgltf_load_buffers(&opts, data.get(), QFile::encodeName(QFileInfo(path).absoluteFilePath()).constData());
    if (r != cgltf_result_success) {
        *errorOut = QStringLiteral("%1: %2").arg(fileName, ctx.error.isEmpty() ? cgltfResultText(r) : ctx.error);
        return false;
    }
    r = cgltf_validate(data.get());
    if (r != cgltf_result_success) {
        *errorOut = QStringLiteral("%1: %2").arg(fileName, cgltfResultText(r));
        return false;
    }

    MeshData &m = *out;
    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material &src = data->materials[i];
        MeshMaterial mat;
        mat.name = src.name ? QString::fromUtf8(src.name) : QStringLiteral("material %1").arg(i);
        if (src.has_pbr_metallic_roughness) {
            const cgltf_pbr_metallic_roughness &pbr = src.pbr_metallic_roughness;
            std::copy(pbr.base_color_factor, pbr.base_color_factor + 4, mat.baseColor);
            mat.metallic = pbr.metallic_factor;
            mat.roughness = pbr.roughness_factor;
            const cgltf_texture *tex = pbr.base_color_texture.texture;
            if (tex && tex->image && tex->image->uri && !isDataUri(tex->image->uri))
                mat.baseColorTexture = decodedUri(tex->image->uri);
        } else if (src.has_pbr_specular_glossiness) {
            std::copy(src.pbr_specular_glossiness.diffuse_factor, src.pbr_specular_glossiness.diffuse_factor + 4,
                      mat.baseColor);
            mat.roughness = 1.f - src.pbr_specular_glossiness.glossiness_factor;
        }
        // Texture maps are not applied, only factors. An emissive factor that scales an emissive texture is
        // usually (1,1,1); taken alone it would make the whole surface glow, so it is dropped in that case.
        const float strength = src.has_emissive_strength ? src.emissive_strength.emissive_strength : 1.f;
        if (!src.emissive_texture.texture)
            for (int k = 0; k < 3; ++k)
                mat.emissive[k] = src.emissive_factor[k] * strength;
        m.materials.append(mat);
    }
    int defaultMaterial = -1;

    // Which mesh instances to draw: the default scene's nodes; else every node with a mesh; else every mesh.
    struct Instance {
        const cgltf_mesh *mesh;
        QMatrix4x4 transform;
        QString name;
    };
    QVector<Instance> instances;
    QVector<cgltf_node *> nodes;
    const cgltf_scene *scene = data->scene ? data->scene : (data->scenes_count ? &data->scenes[0] : nullptr);
    if (scene) {
        for (cgltf_size i = 0; i < scene->nodes_count; ++i)
            collectSceneNodes(scene->nodes[i], &nodes);
    } else {
        for (cgltf_size i = 0; i < data->nodes_count; ++i)
            if (data->nodes[i].mesh)
                nodes.append(&data->nodes[i]);
    }
    for (cgltf_node *node : nodes) {
        float world[16];
        cgltf_node_transform_world(node, world);
        // cgltf is column-major; QMatrix4x4(const float *) takes row-major.
        instances.append({node->mesh, QMatrix4x4(world).transposed(),
                          QString::fromUtf8(node->name ? node->name : (node->mesh->name ? node->mesh->name : ""))});
    }
    if (instances.isEmpty())
        for (cgltf_size i = 0; i < data->meshes_count; ++i)
            instances.append({&data->meshes[i], QMatrix4x4(),
                              QString::fromUtf8(data->meshes[i].name ? data->meshes[i].name : "")});

    QVector<bool> hasTangent;
    bool skippedNonTriangles = false;
    for (const Instance &inst : instances) {
        const QMatrix4x4 &M = inst.transform;
        const QMatrix4x4 N = M.inverted().transposed();
        const bool mirrored = M.determinant() < 0.f;
        for (cgltf_size pi = 0; pi < inst.mesh->primitives_count; ++pi) {
            const cgltf_primitive &prim = inst.mesh->primitives[pi];
            if (prim.type != cgltf_primitive_type_triangles && prim.type != cgltf_primitive_type_triangle_strip
                && prim.type != cgltf_primitive_type_triangle_fan) {
                skippedNonTriangles = true;
                continue;
            }
            const cgltf_accessor *aPos = nullptr, *aNrm = nullptr, *aUv = nullptr, *aTan = nullptr;
            for (cgltf_size ai = 0; ai < prim.attributes_count; ++ai) {
                const cgltf_attribute &a = prim.attributes[ai];
                if (a.type == cgltf_attribute_type_position) aPos = a.data;
                else if (a.type == cgltf_attribute_type_normal) aNrm = a.data;
                else if (a.type == cgltf_attribute_type_texcoord && a.index == 0) aUv = a.data;
                else if (a.type == cgltf_attribute_type_tangent) aTan = a.data;
            }
            if (!aPos || aPos->count == 0)
                continue;
            const cgltf_size vcount = aPos->count;
            QString err;
            QVector<uint32_t> tris = primitiveTriangles(prim, vcount, &err);
            if (!err.isEmpty()) {
                *errorOut = QStringLiteral("%1, mesh \"%2\": %3").arg(fileName, inst.name, err);
                return false;
            }
            if (tris.isEmpty())
                continue;
            auto unpack = [](const cgltf_accessor *a, int comps, cgltf_size count) {
                QVector<float> v;
                if (!a || a->count < count)
                    return v;
                v.resize(qsizetype(count * cgltf_num_components(a->type)));
                cgltf_accessor_unpack_floats(a, v.data(), cgltf_size(v.size()));
                if (int(cgltf_num_components(a->type)) != comps)
                    v.clear();
                return v;
            };
            const QVector<float> pos = unpack(aPos, 3, vcount);
            const QVector<float> nrm = unpack(aNrm, 3, vcount);
            const QVector<float> uv = unpack(aUv, 2, vcount);
            const QVector<float> tan = unpack(aTan, 4, vcount);
            if (pos.isEmpty())
                continue;

            uint32_t mat;
            if (prim.material) {
                mat = uint32_t(prim.material - data->materials);
            } else {
                if (defaultMaterial < 0) {
                    defaultMaterial = int(m.materials.size());
                    m.materials.append(makeMaterial(QStringLiteral("default")));
                }
                mat = uint32_t(defaultMaterial);
            }

            auto emitVertex = [&](uint32_t i, const QVector3D *flatNormal) {
                const QVector3D p = M.map(QVector3D(pos[i * 3], pos[i * 3 + 1], pos[i * 3 + 2]));
                QVector3D n = flatNormal ? *flatNormal
                                         : N.mapVector(QVector3D(nrm[i * 3], nrm[i * 3 + 1], nrm[i * 3 + 2]));
                n = n.lengthSquared() > 0.f ? n.normalized() : QVector3D(0, 1, 0);
                const float u = uv.isEmpty() ? 0.f : uv[i * 2];
                const float v = uv.isEmpty() ? 0.f : uv[i * 2 + 1];
                const float vtx[8] = {p.x(), p.y(), p.z(), n.x(), n.y(), n.z(), u, v};
                for (float x : vtx)
                    m.vertices.append(x);
                if (!tan.isEmpty()) {
                    const QVector3D t = M.mapVector(QVector3D(tan[i * 4], tan[i * 4 + 1], tan[i * 4 + 2])).normalized();
                    const float w = (tan[i * 4 + 3] < 0.f ? -1.f : 1.f) * (mirrored ? -1.f : 1.f);
                    m.tangents << t.x() << t.y() << t.z() << w;
                } else {
                    m.tangents << 0.f << 0.f << 0.f << 1.f;
                }
                hasTangent.append(!tan.isEmpty());
                m.vertexMaterials.append(mat);
            };

            MeshPart part;
            part.name = inst.name;
            part.firstIndex = uint32_t(m.indices.size());
            part.material = mat;
            if (nrm.isEmpty()) {
                // glTF: "When normals are not specified, client implementations MUST calculate flat normals."
                for (qsizetype t = 0; t + 2 < tris.size(); t += 3) {
                    uint32_t a = tris[t], b = tris[t + 1], c = tris[t + 2];
                    if (mirrored)
                        std::swap(b, c);
                    const QVector3D pa = M.map(QVector3D(pos[a * 3], pos[a * 3 + 1], pos[a * 3 + 2]));
                    const QVector3D pb = M.map(QVector3D(pos[b * 3], pos[b * 3 + 1], pos[b * 3 + 2]));
                    const QVector3D pc = M.map(QVector3D(pos[c * 3], pos[c * 3 + 1], pos[c * 3 + 2]));
                    const QVector3D fn = QVector3D::crossProduct(pb - pa, pc - pa).normalized();
                    for (uint32_t k : {a, b, c}) {
                        m.indices.append(uint32_t(m.vertexCount()));
                        emitVertex(k, &fn);
                    }
                }
            } else {
                const uint32_t base = uint32_t(m.vertexCount());
                for (uint32_t i = 0; i < uint32_t(vcount); ++i)
                    emitVertex(i, nullptr);
                for (qsizetype t = 0; t + 2 < tris.size(); t += 3) {
                    m.indices.append(base + tris[t]);
                    m.indices.append(base + tris[mirrored ? t + 2 : t + 1]);
                    m.indices.append(base + tris[mirrored ? t + 1 : t + 2]);
                }
            }
            part.indexCount = uint32_t(m.indices.size()) - part.firstIndex;
            m.parts.append(part);
        }
    }
    if (skippedNonTriangles)
        m.warnings.append(QStringLiteral("points and lines were skipped; only triangles are drawn"));
    if (m.indices.isEmpty()) {
        *errorOut = QStringLiteral("%1 has no triangle meshes").arg(fileName);
        return false;
    }
    finalizeMesh(m, hasTangent, options);
    return true;
}

QStringList gltfDependencies(const QString &path)
{
    QStringList deps;
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return deps;
    const QByteArray bytes = f.readAll();
    cgltf_options opts{};
    cgltf_data *raw = nullptr;
    if (cgltf_parse(&opts, bytes.constData(), cgltf_size(bytes.size()), &raw) != cgltf_result_success)
        return deps;
    CgltfPtr data(raw);
    const QString dir = QFileInfo(path).absolutePath();
    auto add = [&](const char *uri) {
        if (!uri || isDataUri(uri))
            return;
        const QString rel = decodedUri(uri);
        if (!resolveInside(dir, rel).isEmpty() && !deps.contains(rel))
            deps << rel;
    };
    for (cgltf_size i = 0; i < data->buffers_count; ++i)
        add(data->buffers[i].uri);
    for (cgltf_size i = 0; i < data->images_count; ++i)
        add(data->images[i].uri);
    return deps;
}

bool isGltf(const QString &path)
{
    const QString s = QFileInfo(path).suffix().toLower();
    return s == QLatin1String("gltf") || s == QLatin1String("glb");
}

} // namespace

// ---------------------------------------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------------------------------------

QVector<float> MeshData::rasterVertexData() const
{
    const int n = vertexCount();
    QVector<float> out(qsizetype(n) * kRasterFloatsPerVertex);
    float *o = out.data();
    for (int i = 0; i < n; ++i, o += kRasterFloatsPerVertex) {
        std::memcpy(o, vertices.constData() + qsizetype(i) * kFloatsPerVertex, 8 * sizeof(float));
        std::memcpy(o + 8, tangents.constData() + qsizetype(i) * kFloatsPerTangent, 4 * sizeof(float));
        const uint32_t mat = i < vertexMaterials.size() ? vertexMaterials[i] : 0u;
        std::memcpy(o + 12, &mat, sizeof(uint32_t));
    }
    return out;
}

QVector<float> MeshData::gpuMaterialData() const
{
    QVector<MeshMaterial> mats = materials;
    if (mats.isEmpty())
        mats.append(makeMaterial());
    QVector<float> out;
    out.reserve(mats.size() * kFloatsPerMaterial);
    for (const MeshMaterial &mm : mats) {
        out << mm.baseColor[0] << mm.baseColor[1] << mm.baseColor[2] << mm.baseColor[3];
        out << mm.emissive[0] << mm.emissive[1] << mm.emissive[2] << mm.metallic;
        out << mm.roughness << 0.f << 0.f << 0.f;
    }
    return out;
}

bool isSupportedMeshFile(const QString &path)
{
    return isGltf(path) || QFileInfo(path).suffix().compare(QLatin1String("obj"), Qt::CaseInsensitive) == 0;
}

QString meshFileDialogFilter()
{
    return QStringLiteral("Meshes (*.obj *.gltf *.glb);;Wavefront OBJ (*.obj);;glTF 2.0 (*.gltf *.glb)");
}

bool loadMeshFile(const QString &path, MeshData *out, const MeshLoadOptions &options, QString *errorOut)
{
    QString err;
    MeshData m;
    bool ok = false;
    if (!QFileInfo::exists(path))
        err = QStringLiteral("mesh file not found: %1").arg(path);
    else if (!isSupportedMeshFile(path))
        err = QStringLiteral("%1: unsupported mesh format (use .obj, .gltf or .glb)").arg(QFileInfo(path).fileName());
    else
        ok = isGltf(path) ? loadGltf(path, &m, options, &err) : loadObj(path, &m, options, &err);
    if (!ok)
        m = MeshData();
    if (out)
        *out = m;
    if (errorOut)
        *errorOut = ok ? QString() : err;
    return ok;
}

namespace {
struct CacheEntry {
    qint64 size = -1;
    QDateTime mtime;
    bool ok = false;
    QString error;
    MeshData mesh;
};
QMutex g_cacheMutex;
QHash<QString, CacheEntry> g_cache;

QString cacheKey(const QString &absPath, const MeshLoadOptions &o)
{
    return absPath + (o.fitToUnitSphere ? QStringLiteral("|fit") : QStringLiteral("|raw"));
}
} // namespace

MeshCacheState meshCacheLookup(const QString &path, const MeshLoadOptions &options, MeshData *out,
                               QString *errorOut)
{
    const QFileInfo fi(path);
    if (!fi.exists())
        return MeshCacheState::Missing;
    const QString key = cacheKey(fi.absoluteFilePath(), options);
    QMutexLocker lock(&g_cacheMutex);
    auto it = g_cache.constFind(key);
    if (it == g_cache.cend() || it->size != fi.size() || it->mtime != fi.lastModified())
        return MeshCacheState::Missing;
    if (out)
        *out = it->mesh; // implicitly shared, no deep copy
    if (errorOut)
        *errorOut = it->error;
    return it->ok ? MeshCacheState::Ready : MeshCacheState::Failed;
}

bool loadMeshFileCached(const QString &path, MeshData *out, const MeshLoadOptions &options, QString *errorOut)
{
    const MeshCacheState st = meshCacheLookup(path, options, out, errorOut);
    if (st != MeshCacheState::Missing)
        return st == MeshCacheState::Ready;

    const QFileInfo fi(path);
    if (!fi.exists())
        return loadMeshFile(path, out, options, errorOut);
    CacheEntry e;
    e.size = fi.size();
    e.mtime = fi.lastModified();
    e.ok = loadMeshFile(fi.absoluteFilePath(), &e.mesh, options, &e.error);
    if (out)
        *out = e.mesh;
    if (errorOut)
        *errorOut = e.error;
    QMutexLocker lock(&g_cacheMutex);
    if (g_cache.size() >= 4)
        g_cache.clear(); // tiny cache: the raster and RT previews normally share one mesh
    g_cache.insert(cacheKey(fi.absoluteFilePath(), options), e);
    return e.ok;
}

QStringList meshFileDependencies(const QString &path)
{
    if (isGltf(path))
        return gltfDependencies(path);
    return objDependencies(path);
}
