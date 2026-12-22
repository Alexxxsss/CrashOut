#include "Core/Profiler.h"

#include "Model.h"
#include "Core/Debug.h"
#include "GpuSkinning.h"
#include "Renderer.h"
#include "Material.h"
#include "Texture.h"
#include "Ecs/Components.h"
#include "Animation/FbxImport.h"
#include "Core/AssetPath.h"
#include "Core/AssetPack.h"
#include <sstream>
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

Model::Model() = default;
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
    mySourceVertices.clear(); myBindVertices.clear(); ResetSkinning();
    myPickPositions.clear();
    for(const auto& v:vertices) myPickPositions.emplace_back(v.position.x,v.position.y,v.position.z);
    myPickIndices=indices;
    DirectX::BoundingBox::CreateFromPoints(myBounds,myPickPositions.size(),myPickPositions.data(),sizeof(DirectX::XMFLOAT3));
    myVertexBuffer = CreateVertexBuffer(vertices); CreateIndexBuffer(indices);
    myParts={{"Mesh",0,myIndexCount,0}};
    myImportedMaterials.clear(); myMaterialNames.clear();
}

void Model::Create(const std::string& path)
{
    const bool inPack = CrashOut::AssetPack::Contains(std::filesystem::u8path(path));
    if (!inPack && !std::filesystem::is_regular_file(path))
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
    mySourceVertices.clear(); myBindVertices.clear(); ResetSkinning();

    tinyobj::attrib_t attrib;
    std::vector<tinyobj::shape_t> shapes;
    std::vector<tinyobj::material_t> materials;

    std::string error;

    std::string baseDir =
        std::filesystem::path(path).parent_path().string();

    if (!baseDir.empty())
        baseDir += "/";

    bool success = false;
    if (auto objText = CrashOut::AssetPack::ReadText(std::filesystem::u8path(path)))
    {
        std::istringstream objStream(*objText);
        success = tinyobj::LoadObj(&attrib, &shapes, &materials, &error, &objStream, nullptr, true);
    }
    else
    {
        success = tinyobj::LoadObj(
            &attrib,
            &shapes,
            &materials,
            &error,
            path.c_str(),
            baseDir.c_str(),
            true
        );
    }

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

    myVertexBuffer = CreateVertexBuffer(vertices);
    CreateIndexBuffer(indices);
    myParts={{"Mesh",0,myIndexCount,0}};
    myImportedMaterials.clear(); myMaterialNames.clear();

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
    ResetSkinning();
    mySkeleton=std::move(data.skeleton);
    myAnimations=std::move(data.clips);
    myBindings=std::move(data.bindings);
    myInfluences=std::move(data.influences);
    mySourceVertices=std::move(data.vertices);
    SkinVertices(mySkeleton.RestPose(),myBindVertices);
    myVertexBuffer = CreateVertexBuffer(myBindVertices);
    CreateIndexBuffer(data.indices);
    myParts=std::move(data.parts);
    myImportedMaterials.clear(); myMaterialNames.clear();
    // Cache color and linear variants separately within this FBX.
    std::map<std::pair<int,bool>,std::shared_ptr<Texture>> textures;
    for(const auto& source:data.materials.materials)
    {
        auto material=std::make_shared<Material>();
        material->Init(myRenderer);
        material->settings=source.settings;
        for(size_t i=0;i<source.textures.size();++i)
        {
            const int index=source.textures[i];
            if(index<0) continue;
            const bool linear=i>=1 && i<=4;
            auto [it,inserted]=textures.try_emplace({index,linear});
            if(inserted)
            {
                const auto& t=data.materials.textures.at(index);
                try
                {
                    auto texture=std::make_shared<Texture>();
                    if(!t.bytes.empty()) texture->LoadMemory(*myRenderer,t.bytes,linear);
                    else if(!t.source.empty()) texture->Load(*myRenderer,t.source.wstring(),linear);
                    else throw std::runtime_error("Missing referenced texture");
                    it->second=std::move(texture);
                }
                catch(const std::exception& e)
                {
                    static constexpr const char* kSlotNames[] = { "Albedo", "Normal", "Roughness", "Metallic", "AO", "Emissive" };
                    const char* slotName = (i < 6) ? kSlotNames[i] : "Texture";
                    CrashOut::Debug::LogWarning(
                        path + " | Material '" + source.name + "' | Slot '" + slotName + "' | Texture '" + t.name + "': " + e.what(),
                        "FBX");
                }
            }
            material->textures[i]=it->second;
        }
        myImportedMaterials.push_back(std::move(material));
        myMaterialNames.push_back(source.name);
    }
    myPickPositions.clear();
    for(const auto& v:myBindVertices) myPickPositions.emplace_back(v.position.x,v.position.y,v.position.z);
    myPickIndices=std::move(data.indices);
    DirectX::BoundingBox::CreateFromPoints(myBounds,myPickPositions.size(),myPickPositions.data(),sizeof(DirectX::XMFLOAT3));
    for(auto& part:myParts)
    {
        auto low=DirectX::XMLoadFloat3(&myPickPositions[myPickIndices[part.firstIndex]]);
        auto high=low;
        for(size_t i=part.firstIndex;i<size_t(part.firstIndex)+part.indexCount;++i)
        {
            auto point=DirectX::XMLoadFloat3(&myPickPositions[myPickIndices[i]]);
            low=DirectX::XMVectorMin(low,point); high=DirectX::XMVectorMax(high,point);
        }
        DirectX::XMStoreFloat3(&part.center,DirectX::XMVectorScale(DirectX::XMVectorAdd(low,high),0.5f));
    }

    // Keep bind vertices in their own buffer. A non-animated entity sharing
    // this model must never overwrite another entity's animated output.
    try
    {
        auto gpu = std::make_unique<CrashOut::GpuSkinning>();
        gpu->Initialize(myRenderer->GetDevice(), CrashOut::AssetPath(L"Shaders/Skinning.hlsl"),
            mySourceVertices, myInfluences, myBindings.size());
        myGpuSkinning = std::move(gpu);
    }
    catch (const std::exception& e)
    {
        // Preserve existing animation behavior if the GPU path is unavailable.
        std::cerr << "[Skinning] Using cached CPU fallback: " << e.what() << '\n';
    }
}

std::vector<CrashOut::SkinMatrix> Model::BuildSkinPalette(const CrashOut::Pose& pose) const
{
    using namespace DirectX;
    const auto globals = mySkeleton.GlobalMatrices(pose);
    std::vector<CrashOut::SkinMatrix> palette(myBindings.size());
    for (size_t i = 0; i < myBindings.size(); ++i)
    {
        const auto& b = myBindings[i];
        const auto m = XMLoadFloat4x4(&b.inverseBind) * XMLoadFloat4x4(&globals[b.node]);
        XMStoreFloat4x4(&palette[i].position, m);
        const auto determinant = XMMatrixDeterminant(m);
        const auto normal = std::abs(XMVectorGetX(determinant)) > 1e-12f
            ? XMMatrixTranspose(XMMatrixInverse(nullptr, m)) : m;
        XMStoreFloat4x4(&palette[i].normal, normal);
    }
    return palette;
}

void Model::SkinVertices(const CrashOut::Pose& pose,std::vector<Vertex>& output) const
{
    using namespace DirectX;
    const auto palette = BuildSkinPalette(pose);
    output=mySourceVertices;
    for(size_t i=0;i<output.size();++i)
    {
        const auto& v=mySourceVertices[i];
        auto p=XMVectorSet(v.position.x,v.position.y,v.position.z,1);
        auto n=XMVectorSet(v.normal.x,v.normal.y,v.normal.z,0);
        auto xp=XMVectorZero(), xn=XMVectorZero();
        for(const auto& w:myInfluences[i])
        {
            xp=XMVectorAdd(xp,XMVectorScale(XMVector3TransformCoord(p,XMLoadFloat4x4(&palette[w.binding].position)),w.weight));
            xn=XMVectorAdd(xn,XMVectorScale(XMVector3TransformNormal(n,XMLoadFloat4x4(&palette[w.binding].normal)),w.weight));
        }
        if(XMVectorGetX(XMVector3LengthSq(xn))>1e-12f) xn=XMVector3Normalize(xn); else xn=n;
        output[i].position=VertexPosition(XMVectorGetX(xp),XMVectorGetY(xp),XMVectorGetZ(xp));
        output[i].normal=VertexNormal(XMVectorGetX(xn),XMVectorGetY(xn),XMVectorGetZ(xn));
    }
}

Microsoft::WRL::ComPtr<ID3D11Buffer> Model::CreateVertexBuffer(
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

    Microsoft::WRL::ComPtr<ID3D11Buffer> buffer;
    DX::Check(device->CreateBuffer(&desc, &data, buffer.GetAddressOf()));
    return buffer;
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

void Model::ResetSkinning()
{
    myGpuSkinning.reset();
    myCpuSkinnedBuffer.Reset();
    myCachedPose.clear();
    myDeformedVertices.clear();
}

namespace
{
    // Compare values rather than pose addresses: each AnimationPlayer can
    // update its existing vector in place, and multiple entities share Models.
    bool SamePose(const CrashOut::Pose& a, const CrashOut::Pose& b)
    {
        return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
            [](const CrashOut::BoneTransform& x, const CrashOut::BoneTransform& y) {
                return x.translation.x == y.translation.x && x.translation.y == y.translation.y &&
                    x.translation.z == y.translation.z && x.rotation.x == y.rotation.x &&
                    x.rotation.y == y.rotation.y && x.rotation.z == y.rotation.z &&
                    x.rotation.w == y.rotation.w && x.scale.x == y.scale.x &&
                    x.scale.y == y.scale.y && x.scale.z == y.scale.z;
            });
    }
}

ID3D11Buffer* Model::GetDrawVertexBuffer(const CrashOut::Pose* pose)
{
    if (mySourceVertices.empty() || !pose || pose->empty() ||
        pose->size() != mySkeleton.nodes.size())
        return myVertexBuffer.Get();

    // Reuse the last deformation when the same pose is drawn in another pass.
    // Distinct poses are recomputed, in draw order, even for shared models.
    if (!SamePose(myCachedPose, *pose))
    {
        auto* context = myRenderer->GetContext();
        if (myGpuSkinning)
            myGpuSkinning->Deform(context, BuildSkinPalette(*pose));
        else
        {
            SkinVertices(*pose, myDeformedVertices);
            if (!myCpuSkinnedBuffer)
                myCpuSkinnedBuffer = CreateVertexBuffer(myDeformedVertices);
            else
                context->UpdateSubresource(myCpuSkinnedBuffer.Get(), 0, nullptr,
                    myDeformedVertices.data(), 0, 0);
        }
        myCachedPose = *pose;
    }

    return myGpuSkinning ? myGpuSkinning->GetVertexBuffer() : myCpuSkinnedBuffer.Get();
}

Material* Model::ResolveMaterial(size_t part,const MaterialComponent* component) const
{
    if(component)
    {
        auto it=component->parts.find(part);
        if(it!=component->parts.end() && it->second.material) return it->second.material.get();
        if(component->material) return component->material.get();
    }
    const auto index=myParts.at(part).materialIndex;
    return index<myImportedMaterials.size()?myImportedMaterials[index].get():nullptr;
}

const std::string& Model::GetMaterialName(size_t part) const
{
    static const std::string fallback="Default";
    const auto index=myParts.at(part).materialIndex;
    return index<myMaterialNames.size()?myMaterialNames[index]:fallback;
}

void Model::Render(const CrashOut::Pose* pose)
{
    RenderRange(0,myIndexCount,pose);
}

void Model::RenderPart(size_t part,const CrashOut::Pose* pose)
{
    const auto& section=myParts.at(part);
    RenderRange(section.firstIndex,section.indexCount,pose);
}

void Model::RenderInstanced(uint32_t instanceCount)
{
    if (!instanceCount || !myIndexCount || !myVertexBuffer || !myIndexBuffer) return;

    auto* context = myRenderer->GetContext();
    ID3D11Buffer* vertices = GetDrawVertexBuffer(nullptr);
    UINT stride = sizeof(Vertex), offset = 0;
    context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);
    context->IASetIndexBuffer(myIndexBuffer.Get(), DXGI_FORMAT_R32_UINT, 0);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    context->DrawIndexedInstanced(myIndexCount, instanceCount, 0, 0, 0);

    if (auto* sample = CrashOut::Profiler::GetFrame())
    {
        ++sample->modelDraws;
        sample->modelVertices += uint64_t(myVertexCount) * instanceCount;
        sample->modelTriangles += uint64_t(myIndexCount / 3) * instanceCount;
    }
}

void Model::RenderRange(uint32_t first,uint32_t count,const CrashOut::Pose* pose)
{
    if (!count || !myVertexBuffer || !myIndexBuffer)
        return;

    ID3D11DeviceContext* context = myRenderer->GetContext();

    ID3D11Buffer* vertices = GetDrawVertexBuffer(pose);
    UINT stride = sizeof(Vertex);
    UINT offset = 0;

    context->IASetVertexBuffers(0, 1, &vertices, &stride, &offset);

    context->IASetIndexBuffer(
        myIndexBuffer.Get(),
        DXGI_FORMAT_R32_UINT,
        0
    );

    context->IASetPrimitiveTopology(
        D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST
    );

    context->DrawIndexed(count, first, 0);
    if (auto* sample = CrashOut::Profiler::GetFrame())
    {
        ++sample->modelDraws;
        sample->modelVertices += myVertexCount;
        sample->modelTriangles += count / 3;
    }
}


bool Model::Raycast(DirectX::FXMVECTOR origin, DirectX::FXMVECTOR direction, float& distance,size_t* part,const CrashOut::Pose* pose) const
{
    using namespace DirectX;
    float hit = 0.0f;
    if(myPickIndices.empty()) return false;
    const bool animated=pose && !mySourceVertices.empty() && pose->size()==mySkeleton.nodes.size();
    std::vector<Vertex> deformed;
    if(animated) SkinVertices(*pose,deformed);
    else if(!myBounds.Intersects(origin,direction,hit)) return false;
    auto position=[&](uint32_t index) {
        if(!animated) return XMLoadFloat3(&myPickPositions[index]);
        const auto& p=deformed[index].position;
        return XMVectorSet(p.x,p.y,p.z,1);
    };
    bool found = false;
    size_t section=0;
    for (size_t i = 0; i + 2 < myPickIndices.size(); i += 3)
    {
        while(section+1<myParts.size() && i>=myParts[section+1].firstIndex) ++section;
        if (TriangleTests::Intersects(origin, direction,
            position(myPickIndices[i]),
            position(myPickIndices[i+1]),
            position(myPickIndices[i+2]), hit) &&
            (!found || hit < distance))
        {
            distance = hit;
            if(part) *part=section;
            found = true;
        }
    }
    return found;
}
