#include "Core/Profiler.h"

#include "Model.h"
#include "Renderer.h"
#include "Animation/FbxImport.h"
#include <cctype>
#include <limits>

#include <iostream>
#include <vector>
#include <map>
#include <filesystem>
#include <stdexcept>
#include <algorithm>
#include <tuple>
#include <cmath>
#include <utility>

#define TINYOBJLOADER_IMPLEMENTATION
#include "../External/tiny_obj_loader.h"

Model::~Model() = default;

void Model::Init(Renderer* renderer)
{
    myRenderer = renderer;
}

void Model::CreateProcedural(const std::vector<Vertex>& vertices,const std::vector<uint32_t>& indices)
{
    if(vertices.empty() || indices.empty() || indices.size()%3)
        throw std::invalid_argument("Invalid procedural mesh");
    for(auto i:indices) if(i>=vertices.size()) throw std::invalid_argument("Invalid procedural index");
    mySkeleton={}; myAnimations.clear(); myBindings.clear(); myInfluences.clear();
    mySourceVertices.clear(); myBindVertices.clear(); myDeformedVertices.clear();
    myPickPositions.clear();
    for(const auto& v:vertices) myPickPositions.emplace_back(v.position.x,v.position.y,v.position.z);
    myPickIndices=indices;
    DirectX::BoundingBox::CreateFromPoints(myBounds,myPickPositions.size(),myPickPositions.data(),sizeof(DirectX::XMFLOAT3));
    CreateVertexBuffer(vertices); CreateIndexBuffer(indices);
}

void Model::Create(const std::string& path)
{
    if (!std::filesystem::is_regular_file(path))
    {
        throw std::runtime_error(
            "Model file does not exist: " + path
        );
    }

    auto extension=std::filesystem::path(path).extension().string();
    std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    if(extension==".fbx") { CreateFbx(path); return; }
    if(extension!=".obj") throw std::runtime_error("Unsupported model type: "+path);
    mySkeleton={}; myAnimations.clear(); myBindings.clear(); myInfluences.clear();
    mySourceVertices.clear(); myBindVertices.clear(); myDeformedVertices.clear();

    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;

    std::string error;

    std::string baseDir =
        std::filesystem::path(path).parent_path().string();

    if (!baseDir.empty())
        baseDir += "/";

    bool success = tinyobj::LoadObj(
        &attrib,
        &shapes,
        &materials,
        &error,
        path.c_str(),
        baseDir.c_str(),
        true
    );

    if (!success)
    {
        throw std::runtime_error(
            "Failed to load model: " + path + "\n" + error
        );
    }

    if (!error.empty())
        std::cerr << error << std::endl;

    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;

    // Separate vertices by position, UV AND normal index.
    // A cube needs multiple normals at the same position (sharp edges).
    std::map<std::tuple<int, int, int>, uint32_t> uniqueVertices;
    std::vector<bool> missingNormals;

    for (const auto& shape : shapes)
    {
        for (const auto& index : shape.mesh.indices)
        {
            auto key = std::make_tuple(
                index.vertex_index,
                index.texcoord_index,
                index.normal_index
            );

            auto it = uniqueVertices.find(key);

            if (it != uniqueVertices.end())
            {
                indices.push_back(it->second);
                continue;
            }

            if (index.vertex_index < 0 ||
                static_cast<size_t>(index.vertex_index) >=
                attrib.vertices.size() / 3)
            {
                throw std::runtime_error(
                    "Invalid vertex index: " + path
                );
            }

            size_t positionIndex =
                3 * static_cast<size_t>(index.vertex_index);

            float x = attrib.vertices[positionIndex + 0];
            float y = attrib.vertices[positionIndex + 1];
            float z = attrib.vertices[positionIndex + 2];

            float u = 0.0f;
            float v = 0.0f;

            if (index.texcoord_index >= 0)
            {
                if (static_cast<size_t>(index.texcoord_index) >=
                    attrib.texcoords.size() / 2)
                {
                    throw std::runtime_error(
                        "Invalid UV index: " + path
                    );
                }

                size_t uvIndex =
                    2 * static_cast<size_t>(index.texcoord_index);

                u = attrib.texcoords[uvIndex + 0];
                v = 1.0f - attrib.texcoords[uvIndex + 1];
            }

            float nx = 0.0f;
            float ny = 0.0f;
            float nz = 0.0f;
            const bool missingNormal = index.normal_index < 0;

            if (!missingNormal)
            {
                if (static_cast<size_t>(index.normal_index) >=
                    attrib.normals.size() / 3)
                    throw std::runtime_error("Invalid normal index: " + path);

                size_t n = 3 * static_cast<size_t>(index.normal_index);
                nx = attrib.normals[n + 0];
                ny = attrib.normals[n + 1];
                nz = attrib.normals[n + 2];
            }

            Vertex vertex =
            {
                VertexPosition(x, y, -z),
                VertexTextureUV(u, v),
                VertexNormal(nx, ny, -nz)
            };

            uint32_t newIndex =
                static_cast<uint32_t>(vertices.size());

            uniqueVertices.emplace(key, newIndex);

            vertices.push_back(vertex);
            missingNormals.push_back(missingNormal);
            indices.push_back(newIndex);
        }
    }

    if (vertices.empty() || indices.empty())
    {
        throw std::runtime_error("Empty model: " + path);
    }

    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        // Mirroring Z changes winding, so fix it before computing normals.
        std::swap(indices[i + 1], indices[i + 2]);

        const auto& a = vertices[indices[i + 0]].position;
        const auto& b = vertices[indices[i + 1]].position;
        const auto& c = vertices[indices[i + 2]].position;

        const float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
        const float acx = c.x - a.x, acy = c.y - a.y, acz = c.z - a.z;
        const float nx = aby * acz - abz * acy;
        const float ny = abz * acx - abx * acz;
        const float nz = abx * acy - aby * acx;

        for (size_t j = 0; j < 3; ++j)
        {
            const uint32_t vertexIndex = indices[i + j];
            if (!missingNormals[vertexIndex])
                continue;
            auto& n = vertices[vertexIndex].normal;
            n.x += nx; n.y += ny; n.z += nz;
        }
    }

    // If an OBJ has no normals, compute smooth normals from its triangles.
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        if (!missingNormals[i])
            continue;
        auto& n = vertices[i].normal;
        const float length = std::sqrt(n.x * n.x + n.y * n.y + n.z * n.z);
        if (length > 0.00001f)
        {
            n.x /= length; n.y /= length; n.z /= length;
        }
        else
        {
            n.x = 0.0f; n.y = 1.0f; n.z = 0.0f;
        }
    }

    CreateVertexBuffer(vertices);
    CreateIndexBuffer(indices);

    myPickPositions.clear();
    myPickPositions.reserve(vertices.size());
    for (const auto& v : vertices)
        myPickPositions.emplace_back(v.position.x, v.position.y, v.position.z);
    myPickIndices = std::move(indices);
    DirectX::BoundingBox::CreateFromPoints(myBounds, myPickPositions.size(),
        myPickPositions.data(), sizeof(DirectX::XMFLOAT3));

    std::cout << "Loaded model: " << path << "\n"
        << "Vertices: " << myVertexCount << "\n"
        << "Indices: " << myIndexCount << "\n"
        << "Triangles: " << myIndexCount / 3
        << std::endl;
}

void Model::CreateFbx(const std::string& path)
{
    auto data=CrashOut::ImportFbxModel(std::filesystem::u8path(path));
    mySkeleton=std::move(data.skeleton);
    myAnimations=std::move(data.clips);
    myBindings=std::move(data.bindings);
    myInfluences=std::move(data.influences);
    mySourceVertices=std::move(data.vertices);
    SkinVertices(mySkeleton.RestPose(),myBindVertices);
    CreateVertexBuffer(myBindVertices);
    CreateIndexBuffer(data.indices);
    myPickPositions.clear();
    for(const auto& v:myBindVertices) myPickPositions.emplace_back(v.position.x,v.position.y,v.position.z);
    myPickIndices=std::move(data.indices);
    DirectX::BoundingBox::CreateFromPoints(myBounds,myPickPositions.size(),myPickPositions.data(),sizeof(DirectX::XMFLOAT3));
}

void Model::SkinVertices(const CrashOut::Pose& pose,std::vector<Vertex>& output) const
{
    using namespace DirectX;
    const auto globals=mySkeleton.GlobalMatrices(pose);
    std::vector<XMFLOAT4X4> matrices(myBindings.size()), normals(myBindings.size());
    for(size_t i=0;i<myBindings.size();++i)
    {
        const auto& b=myBindings[i];
        const auto m=XMLoadFloat4x4(&b.inverseBind)*XMLoadFloat4x4(&globals[b.node]);
        XMStoreFloat4x4(&matrices[i],m);
        auto determinant=XMMatrixDeterminant(m);
        auto normal=std::abs(XMVectorGetX(determinant))>1e-12f ? XMMatrixTranspose(XMMatrixInverse(nullptr,m)) : m;
        XMStoreFloat4x4(&normals[i],normal);
    }
    output=mySourceVertices;
    for(size_t i=0;i<output.size();++i)
    {
        const auto& v=mySourceVertices[i];
        auto p=XMVectorSet(v.position.x,v.position.y,v.position.z,1);
        auto n=XMVectorSet(v.normal.x,v.normal.y,v.normal.z,0);
        auto xp=XMVectorZero(), xn=XMVectorZero();
        for(const auto& w:myInfluences[i])
        {
            xp=XMVectorAdd(xp,XMVectorScale(XMVector3TransformCoord(p,XMLoadFloat4x4(&matrices[w.binding])),w.weight));
            xn=XMVectorAdd(xn,XMVectorScale(XMVector3TransformNormal(n,XMLoadFloat4x4(&normals[w.binding])),w.weight));
        }
        if(XMVectorGetX(XMVector3LengthSq(xn))>1e-12f) xn=XMVector3Normalize(xn); else xn=n;
        output[i].position=VertexPosition(XMVectorGetX(xp),XMVectorGetY(xp),XMVectorGetZ(xp));
        output[i].normal=VertexNormal(XMVectorGetX(xn),XMVectorGetY(xn),XMVectorGetZ(xn));
    }
}

void Model::CreateVertexBuffer(
    const std::vector<Vertex>& vertices)
{
    ID3D11Device* device = myRenderer->GetDevice();

    if(vertices.size()>(std::numeric_limits<UINT>::max)()/sizeof(Vertex))
        throw std::runtime_error("Model vertex buffer too large");
    myVertexCount = static_cast<uint32_t>(vertices.size());

    D3D11_BUFFER_DESC desc = {};
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.ByteWidth = static_cast<UINT>(
        sizeof(Vertex) * vertices.size()
        );
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;

    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = vertices.data();

    DX::Check(device->CreateBuffer(
        &desc,
        &data,
        myVertexBuffer.ReleaseAndGetAddressOf()
    ));
}

void Model::CreateIndexBuffer(
    const std::vector<uint32_t>& indices)
{
    ID3D11Device* device = myRenderer->GetDevice();

    if(indices.size()>(std::numeric_limits<UINT>::max)()/sizeof(uint32_t))
        throw std::runtime_error("Model index buffer too large");
    myIndexCount = static_cast<uint32_t>(indices.size());

    D3D11_BUFFER_DESC desc = {};
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.ByteWidth = static_cast<UINT>(
        sizeof(uint32_t) * indices.size()
        );
    desc.BindFlags = D3D11_BIND_INDEX_BUFFER;

    D3D11_SUBRESOURCE_DATA data = {};
    data.pSysMem = indices.data();

    DX::Check(device->CreateBuffer(
        &desc,
        &data,
        myIndexBuffer.ReleaseAndGetAddressOf()
    ));
}

void Model::Render(const CrashOut::Pose* pose)
{
    if (!myVertexBuffer || !myIndexBuffer)
        return;

    ID3D11DeviceContext* context = myRenderer->GetContext();

    // The resource cache shares models. Upload this entity's vertices immediately before
    // each draw (including shadows), and restore bind vertices for entities without a pose.
    if (!mySourceVertices.empty())
    {
        const auto* vertices=&myBindVertices;
        if(pose && pose->size()==mySkeleton.nodes.size())
        {
            SkinVertices(*pose,myDeformedVertices);
            vertices=&myDeformedVertices;
        }
        context->UpdateSubresource(myVertexBuffer.Get(),0,nullptr,vertices->data(),0,0);
    }
    UINT stride = sizeof(Vertex);
    UINT offset = 0;

    context->IASetVertexBuffers(
        0, 1, myVertexBuffer.GetAddressOf(),
        &stride, &offset
    );

    context->IASetIndexBuffer(
        myIndexBuffer.Get(),
        DXGI_FORMAT_R32_UINT,
        0
    );

    context->IASetPrimitiveTopology(
        D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST
    );

    context->DrawIndexed(myIndexCount, 0, 0);
    if (auto* sample = CrashOut::Profiler::GetFrame())
    {
        ++sample->modelDraws;
        sample->modelVertices += myVertexCount;
        sample->modelTriangles += myIndexCount / 3;
    }
}


bool Model::Raycast(DirectX::FXMVECTOR origin, DirectX::FXMVECTOR direction, float& distance) const
{
    using namespace DirectX;
    float hit = 0.0f;
    if (myPickIndices.empty() || !myBounds.Intersects(origin, direction, hit)) return false;
    bool found = false;
    for (size_t i = 0; i + 2 < myPickIndices.size(); i += 3)
    {
        if (TriangleTests::Intersects(origin, direction,
            XMLoadFloat3(&myPickPositions[myPickIndices[i]]),
            XMLoadFloat3(&myPickPositions[myPickIndices[i + 1]]),
            XMLoadFloat3(&myPickPositions[myPickIndices[i + 2]]), hit) &&
            (!found || hit < distance))
        {
            distance = hit;
            found = true;
        }
    }
    return found;
}
