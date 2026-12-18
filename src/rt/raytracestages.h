#ifndef RAYTRACESTAGES_H
#define RAYTRACESTAGES_H

#include <QByteArray>
#include <QString>
#include <QVector>

#include <cstdint>

struct RayTraceStageBinary {
    QString kind; // raygen, miss, closest_hit, any_hit, intersection, callable
    QByteArray spirv;
    QString entry;
};

// Scene geometry for the RT preview BLAS. Interleaved vertices: float3 pos, float3 normal, float2 uv
// (8 floats / 32 bytes, same layout as the raster mesh path). Empty = built-in single triangle.
// The vertex and index data are also bound to shaders as storage buffers:
//   [[vk::binding(3, 0)]] StructuredBuffer<float> gVertices;  (8 floats per vertex)
//   [[vk::binding(4, 0)]] StructuredBuffer<uint>  gIndices;   (3 per triangle, use PrimitiveIndex())
// Mesh for the RT preview's BLAS and its shader-visible buffers (bindings 3-7, see README).
struct RtSceneGeometry {
    QVector<float> vertices;          // 8 floats per vertex: position, normal, uv
    QVector<uint32_t> indices;        // 3 per triangle
    QVector<float> tangents;          // 4 floats per vertex (w = bitangent sign)
    QVector<uint32_t> triangleMaterials; // material index per triangle
    QVector<float> materials;         // MeshData::gpuMaterialData() layout, 12 floats per material
};

#endif
